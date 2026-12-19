#include <Arduino.h>
#include <M5Unified.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <TinyGPSPlus.h>
#include <ArduinoJson.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_log.h>
#include "esp_camera.h"
#include "esp_http_server.h"

#include "config.h"
#include "config_store.h"
#include "psram_ring.h"
#include "vesc_uart.h"
#include "control_policy.h"
#include "hud_html.h"
#include "dev_html.h"
#include "icons.h"

// ============================================================================
// グローバル状態・ペリフェラル
// ============================================================================
static RuntimeConfig gCfg;
static PowerPreset   gPresets[PRESET_COUNT];
static VescLimits    gLiveVescLimits;
static volatile bool gVescLimitsRead = false;

HardwareSerial   SerialGPS(1);
HardwareSerial   SerialVesc(2);
TinyGPSPlus      gps;
VescUart         vesc;
PsramRingBuffer  gRing;
ThrottleFilter   gThrFilter;
BreakerAssistState gBrk;

WebServer        httpServer(80);
WebSocketsServer wsServer(82);
WiFiServer       vescTcpServer(VESC_TCP_PORT);
WiFiClient       vescTcpClient;
httpd_handle_t   streamHttpd = nullptr;

static SemaphoreHandle_t gStateMutex    = nullptr;
static SemaphoreHandle_t gVescUartMutex = nullptr;
static SemaphoreHandle_t gLogMutex      = nullptr;
static SemaphoreHandle_t gWifiMutex     = nullptr;

static TelemetryFrame gLatest;
static float   gWhOffset     = 0.0f;
static float   gAhOffset     = 0.0f;
static int32_t gTachoOffset  = 0;

static volatile uint8_t  gDriveMode       = 0;
static volatile bool     gSoftCut         = false;
static volatile bool     gResetTripReq    = false;
static volatile uint32_t gPendingBrkSafeAtMs = 0;

static volatile uint32_t gPitSentOk       = 0;
static volatile uint32_t gPitTotal        = 0;
static volatile bool     gPitLastOk       = false;
static volatile int      gPitLastHttp     = 0;
static volatile bool     gCloudActive     = false;
static volatile bool     gCloudServerHold = false;
static uint32_t          gLastActivityMs  = 0;
static bool              gHasActivityEver = false;

static String gActiveSsid;
static String gActivePass;
static String gApSsid;
static String gMdnsHost = "kv40";
static String gRunId;

static volatile bool gApReady            = false;
static volatile bool gNetReady           = false;
static volatile bool gHttpReady          = false;
static volatile bool gWifiScanInProgress = false;
static volatile bool gPendingWifiConnect = false;
static volatile bool gStaAttemptActive   = false;
static uint32_t      gPendingWifiAtMs    = 0;
static uint32_t      gStaConnectDeadlineMs = 0;
static uint32_t      gManualConnectUntilMs = 0;
static String        gPendingWifiSsid;
static String        gPendingWifiPass;

struct CachedNet {
    String  ssid;
    int32_t rssi;
    int32_t ch;
    bool    enc;
};
static CachedNet gCachedNets[16];
static size_t    gCachedNetCount = 0;

static volatile bool     gOtaInProgress        = false;
static volatile bool     gHallDetectInProgress = false;
static volatile bool     gAutoHallDone         = false;
static volatile uint8_t  gLastHallState        = 0; // 0:未実行(待機), 1:実行中, 2:成功, 3:失敗, 4:スキップ
static volatile uint8_t  gLastHallErr          = 0;
static uint8_t           gLastHallTable[8]     = { 0 };
static volatile bool     gVescBridgeActive     = false;
static volatile float    gTestAmps          = 0.0f;
static volatile uint32_t gTestLastRxMs      = 0;
static volatile float    gSoftThrNorm       = 0.0f;
static volatile uint32_t gSoftThrLastRxMs   = 0;
static volatile uint16_t gLatestRawAdc      = 0;
static volatile int8_t   gVescMotorInvert   = -1; // -1:未読, 0:標準, 1:反転
static volatile bool     gMotorInvertChecked = false;
static uint32_t          gOtaRebootAtMs     = 0;
static String            gOtaError;
static bool              gOtaConfirmed      = false;
static String            gWebLog;
static String            gLastDiagLine;

static m5::board_t       gBoard        = m5::board_t::board_unknown;
static bool              gHasDisplay   = false;
static bool              gImuReady     = false;
static bool              gCamReady     = false;
static int               gCamErr       = -1;
static uint16_t          gCamPid       = 0;
static volatile uint8_t  gCamQuality   = 50;
static volatile uint16_t gCamDelayMs   = 55;
static volatile float    gCamFps       = 0.0f;
static volatile uint32_t gCamLastBytes = 0;

static constexpr size_t MAX_SEND_BATCH = 25;

// ============================================================================
// ログ・イベント記録・文字列ヘルパ
// ============================================================================
struct AppEventEntry {
    uint32_t tsMs = 0;
    uint8_t  level = 0; // 0:INFO, 1:WARN, 2:ERR
    char     code[24] = {0};
    char     detail[120] = {0};
};
static constexpr size_t APP_EVENT_CAP = 50;
static AppEventEntry gAppEvents[APP_EVENT_CAP];
static size_t gAppEventHead  = 0;
static size_t gAppEventCount = 0;

static inline float r1(float v) { return roundf(v * 10.0f) / 10.0f; }
static inline float r2(float v) { return roundf(v * 100.0f) / 100.0f; }
static inline float r3(float v) { return roundf(v * 1000.0f) / 1000.0f; }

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
    if (gWebLog.length() > 3072) gWebLog.remove(0, gWebLog.length() - 2560);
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

static String buildApSsid(const String& veh) {
    String v = veh;
    v.trim();
    if (v.isEmpty()) v = VEHICLE_ID;
    String s = v + "-HUD";
    return (s.length() > 31) ? s.substring(0, 31) : s;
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
    if (isPlaceholderUrl(ingestUrl)) return "";
    int idx = ingestUrl.indexOf("/api/ingest");
    if (idx > 0) return ingestUrl.substring(0, idx);
    int slash = ingestUrl.indexOf('/', 8);
    return (slash > 0) ? ingestUrl.substring(0, slash) : ingestUrl;
}

static void rotateRunId() {
    char buf[40];
    snprintf(buf, sizeof(buf), "%s-%06lx", gCfg.veh.c_str(), static_cast<unsigned long>(esp_random() & 0xFFFFFF));
    gRunId = String(buf);
    Serial.printf("[RUN] New session: %s\n", gRunId.c_str());
}

static volatile bool gApStartFired = false;

static bool startReliableSoftAp(const String& ssid, const char* pass) {
    uint8_t priCh = 1;
    wifi_second_chan_t secCh = WIFI_SECOND_CHAN_NONE;
    int apCh = 1;
    if (WiFi.status() == WL_CONNECTED && esp_wifi_get_channel(&priCh, &secCh) == ESP_OK && priCh >= 1 && priCh <= 13) {
        apCh = static_cast<int>(priCh);
    }
    size_t passLen = pass ? strlen(pass) : 0;
    bool ok = WiFi.softAP(ssid.c_str(), (passLen >= 8) ? pass : nullptr, apCh, 0, 4);
    WiFi.setSleep(false);
    WiFi.setTxPower(WIFI_POWER_15dBm);
    return ok;
}

static String formatHallTableStr(const uint8_t tab[8]) {
    char b[48];
    snprintf(b, sizeof(b), "[%u,%u,%u,%u,%u,%u,%u,%u]",
             tab[0], tab[1], tab[2], tab[3], tab[4], tab[5], tab[6], tab[7]);
    return String(b);
}

static bool runHallDetectionFlow(bool isAuto, uint8_t outTab[8], uint8_t& errOut) {
    memset(outTab, 0, 8);
    errOut = 255;
    gTestAmps = 0.0f;
    gSoftThrNorm = 0.0f;
    gHallDetectInProgress = true;
    gLastHallState = 1;
    delay(60);

    bool ok = false;
    if (gVescUartMutex && xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
        ok = vesc.detectAndApplyHallFoc(HALL_DETECT_CURRENT_A, outTab, errOut, 22000);
        xSemaphoreGive(gVescUartMutex);
    }
    gHallDetectInProgress = false;

    const char* tag = isAuto ? "自動" : "手動";
    if (ok) {
        memcpy(gLastHallTable, outTab, 8);
        gLastHallErr = 0;
        gLastHallState = 2;
        String tbl = formatHallTableStr(outTab);
        recordAppEvent(0, isAuto ? "HALL_AUTO_OK" : "HALL_OK", String(tag) + "HALL同定完了 " + tbl, true);
    } else {
        gLastHallErr = errOut;
        gLastHallState = 3;
        recordAppEvent(1, isAuto ? "HALL_AUTO_NG" : "HALL_NG",
                       String(tag) + "HALL同定失敗 err=" + String(errOut) + " (既存値を維持)", true);
    }
    return ok;
}

static void storeScanResults(int n) {
    if (n < 0) return;
    CachedNet tmp[24];
    size_t cnt = 0;
    for (int i = 0; i < n; ++i) {
        String s = WiFi.SSID(i);
        if (s.isEmpty()) continue;
        int32_t rssi = WiFi.RSSI(i), ch = WiFi.channel(i);
        bool enc = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
        bool merged = false;
        for (size_t k = 0; k < cnt; ++k) {
            if (tmp[k].ssid == s) {
                if (rssi > tmp[k].rssi) { tmp[k].rssi = rssi; tmp[k].ch = ch; tmp[k].enc = enc; }
                merged = true;
                break;
            }
        }
        if (!merged && cnt < 24) tmp[cnt++] = { s, rssi, ch, enc };
    }
    for (size_t i = 0; i < cnt; ++i) {
        for (size_t j = i + 1; j < cnt; ++j) {
            if (tmp[j].rssi > tmp[i].rssi) { CachedNet sw = tmp[i]; tmp[i] = tmp[j]; tmp[j] = sw; }
        }
    }
    gCachedNetCount = min<size_t>(cnt, 16);
    for (size_t i = 0; i < gCachedNetCount; ++i) gCachedNets[i] = tmp[i];
}

// ============================================================================
// カメラ・IMU・OTA共通停止シーケンス
// ============================================================================
static void applyCamPreset(uint8_t mode) {
    gCfg.camMode = mode % 3;
    if (gCfg.camMode == 1)      { gCamQuality = 65; gCamDelayMs = 50; }
    else if (gCfg.camMode == 2) { gCamQuality = 28; gCamDelayMs = 40; }
    else                        { gCamQuality = gCfg.camQuality; gCamDelayMs = gCfg.camDelayMs; }
}

static void prepareForOta() {
    gOtaInProgress = true;
    gTestAmps      = 0.0f;
    gSoftThrNorm   = 0.0f;
    if (vescTcpClient && vescTcpClient.connected()) {
        vescTcpClient.stop();
        gVescBridgeActive = false;
    }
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
}

static bool captureJpegFrame(camera_fb_t*& fbOut, uint8_t*& jpgBuf, size_t& jpgLen, bool& needFree) {
    fbOut = esp_camera_fb_get();
    if (!fbOut) return false;
    jpgBuf = fbOut->buf;
    jpgLen = fbOut->len;
    needFree = false;
    if (fbOut->format != PIXFORMAT_JPEG) {
        if (!frame2jpg(fbOut, constrain(static_cast<int>(gCamQuality), 15, 80), &jpgBuf, &jpgLen)) {
            esp_camera_fb_return(fbOut);
            fbOut = nullptr;
            return false;
        }
        needFree = true;
    }
    gCamLastBytes = static_cast<uint32_t>(jpgLen);
    return true;
}

static void updateCamFps(uint32_t& lastMs, uint32_t nowMs) {
    if (lastMs > 0 && nowMs > lastMs) {
        float instFps = 1000.0f / static_cast<float>(nowMs - lastMs);
        gCamFps = (gCamFps <= 0.1f) ? instFps : (gCamFps * 0.75f + instFps * 0.25f);
    }
    lastMs = nowMs;
}

static esp_err_t streamHandler(httpd_req_t* req) {
    static const char* STREAM_CT = "multipart/x-mixed-replace;boundary=kv40frame";
    static const char* PART_HDR  = "\r\n--kv40frame\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

    esp_err_t res = httpd_resp_set_type(req, STREAM_CT);
    if (res != ESP_OK) return res;
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    char hdrBuf[96];
    uint32_t lastFrameMs = millis();
    uint8_t  goodStreak  = 0;

    while (!gOtaInProgress) {
        uint32_t tStart = millis();
        camera_fb_t* fb = nullptr;
        uint8_t* jpgBuf = nullptr;
        size_t jpgLen = 0;
        bool needFree = false;
        if (!captureJpegFrame(fb, jpgBuf, jpgLen, needFree)) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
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
        updateCamFps(lastFrameMs, nowMs);

        if (gCfg.camMode == 0) {
            if (res != ESP_OK || sendMs > 45) {
                goodStreak  = 0;
                gCamQuality = static_cast<uint8_t>(max(20, static_cast<int>(gCamQuality) - 8));
                gCamDelayMs = static_cast<uint16_t>(min(90, static_cast<int>(gCamDelayMs) + 10));
            } else if (sendMs < 25 && ++goodStreak >= 6) {
                goodStreak  = 0;
                gCamQuality = static_cast<uint8_t>(min(65, static_cast<int>(gCamQuality) + 2));
                gCamDelayMs = static_cast<uint16_t>(max(25, static_cast<int>(gCamDelayMs) - 5));
            } else if (sendMs >= 25) {
                goodStreak = 0;
            }
        }
        if (res != ESP_OK) break;
        vTaskDelay(pdMS_TO_TICKS(constrain(static_cast<int>(gCamDelayMs), 20, 120)));
    }
    gCamFps = 0.0f;
    return res;
}

static void initM5Base() {
    auto cfg = M5.config();
    cfg.serial_baudrate = 0;
    cfg.internal_spk    = false;
    cfg.internal_mic    = false;
    cfg.internal_imu    = false;
    cfg.external_rtc    = false;
    cfg.external_imu    = false;
    M5.begin(cfg);
    gBoard = M5.getBoard();
    gHasDisplay = (gBoard == m5::board_t::board_M5AtomS3R && M5.Display.width() > 0);
    if (gHasDisplay) {
        M5.Display.setBrightness(64);
        M5.Display.fillScreen(TFT_BLACK);
        M5.Display.setTextDatum(top_left);
        M5.Display.setTextSize(1);
        M5.Display.setTextColor(TFT_CYAN, TFT_BLACK);
        M5.Display.drawString(gCfg.veh + " " FW_VERSION, 4, 6);
        M5.Display.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
        M5.Display.drawString("AtomS3R Booting...", 4, 24);
    } else if (M5.In_I2C.isEnabled()) {
        M5.In_I2C.release();
        delay(20);
    }
}

static void updateAtomLcd(const TelemetryFrame& f) {
    if (!gHasDisplay || gOtaInProgress) return;
    auto& lcd = M5.Display;
    char line[32];
    lcd.startWrite();
    lcd.setTextSize(1);
    lcd.setTextDatum(top_left);

    lcd.setTextColor(TFT_CYAN, TFT_BLACK);
    snprintf(line, sizeof(line), "%-8s %-6s", gCfg.veh.c_str(), FW_VERSION);
    lcd.drawString(line, 4, 4);

    bool staOk = (WiFi.status() == WL_CONNECTED);
    lcd.setTextColor(staOk ? TFT_GREEN : TFT_YELLOW, TFT_BLACK);
    String ipLine = staOk ? WiFi.localIP().toString() : gApSsid;
    snprintf(line, sizeof(line), "%-20s", ipLine.c_str());
    lcd.drawString(line, 4, 18);

    if (gHallDetectInProgress) {
        lcd.setTextColor(TFT_YELLOW, TFT_BLACK);
        snprintf(line, sizeof(line), "HALL DETECTING...   ");
        lcd.drawString(line, 4, 34);
    } else {
        lcd.setTextColor(f.vescOk ? TFT_GREEN : TFT_RED, TFT_BLACK);
        snprintf(line, sizeof(line), "VESC:%-2s IMU:%-2s AP:%u ", f.vescOk ? "OK" : "NG", gImuReady ? "OK" : "NG",
                 static_cast<unsigned>(WiFi.softAPgetStationNum()));
        lcd.drawString(line, 4, 34);
    }

    lcd.setTextSize(2);
    lcd.setTextColor(TFT_WHITE, TFT_BLACK);
    snprintf(line, sizeof(line), "%4.1fkm/h", f.speedKmh);
    lcd.drawString(line, 4, 52);

    lcd.setTextColor(f.vBat < gCfg.lowVoltWarn && f.vescOk ? TFT_YELLOW : TFT_GREEN, TFT_BLACK);
    snprintf(line, sizeof(line), "%4.1fV %3.0f%%", f.vBat, f.brkPct);
    lcd.drawString(line, 4, 76);

    lcd.setTextSize(1);
    lcd.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    snprintf(line, sizeof(line), "I:%4.1fA GPS:%02u %s ", f.iBat, static_cast<unsigned>(f.sats), gCfg.brkMode ? "BRK" : "   ");
    lcd.drawString(line, 4, 106);
    lcd.endWrite();
}

static void initCameraOnly() {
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
    cfg.pixel_format  = PIXFORMAT_RGB565;
    cfg.frame_size    = FRAMESIZE_QVGA;
    cfg.fb_count      = 2;
    cfg.fb_location   = CAMERA_FB_IN_PSRAM;
    cfg.grab_mode     = CAMERA_GRAB_LATEST;
    cfg.sccb_i2c_port = 1;

    esp_err_t err = esp_camera_init(&cfg);
    gCamErr = static_cast<int>(err);
    if (err == ESP_OK) {
        if (sensor_t* s = esp_camera_sensor_get()) {
            gCamPid = s->id.PID;
            s->set_vflip(s, gCfg.camVflip ? 1 : 0);
            s->set_hmirror(s, gCfg.camHmirror ? 1 : 0);
        }
        gCamReady = true;
    } else {
        Serial.printf("[CAM] Init failed: 0x%x\n", err);
    }
}

static void initImuOnI2c0() {
    M5.In_I2C.begin(I2C_NUM_0, PIN_IMU_SDA, PIN_IMU_SCL);
    M5.Imu.begin(&M5.In_I2C, m5::board_t::board_M5AtomS3RCam);
    gImuReady = M5.Imu.isEnabled();
}

static void startCameraStreamServer() {
    if (!gCamReady) return;
    httpd_config_t hcfg = HTTPD_DEFAULT_CONFIG();
    hcfg.server_port       = 81;
    hcfg.ctrl_port         = 32769;
    hcfg.core_id           = 1;
    hcfg.task_priority     = 1;
    hcfg.send_wait_timeout = 3;
    hcfg.recv_wait_timeout = 3;
    if (httpd_start(&streamHttpd, &hcfg) == ESP_OK) {
        httpd_uri_t uri = { "/stream", HTTP_GET, streamHandler, nullptr };
        httpd_register_uri_handler(streamHttpd, &uri);
    }
}

// ============================================================================
// WebSocket HUD/Dev 配信JSON (使用キーのみ)
// ============================================================================
static String buildHudJson(const TelemetryFrame& f) {
    JsonDocument doc;
    doc["vok"]   = f.vescOk ? 1 : 0;
    doc["vb"]    = r2(f.vBat);
    doc["ib"]    = r2(f.iBat);
    doc["vm"]    = r2(f.vMot);
    doc["im"]    = r2(f.iMot);
    doc["duty"]  = r3(f.duty);
    doc["pwr"]   = r1(f.powerW);
    doc["pmech"] = r1(f.pMechW);
    doc["eta"]   = (f.sysEffPct >= 0.0f) ? r1(f.sysEffPct) : -1.0f;
    doc["eeta"]  = (f.emEffPct >= 0.0f)  ? r1(f.emEffPct)  : -1.0f;
    doc["rpack"] = r2(gCfg.rpackOhm);
    doc["brk"]   = r1(f.brkPct);
    doc["brkt"]  = r1(f.brkTheta);
    doc["brkm"]  = f.brkMode;
    doc["brka"]  = f.brkGuardActive ? 1 : 0;
    doc["brks"]  = static_cast<int>(roundf(gCfg.brkSafety * 100.0f));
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
    doc["madv"]  = r2(f.mcuAdcVolt);
    doc["cmda"]  = r1(f.cmdCurrentA);
    doc["adc"]   = gLatestRawAdc;
    doc["lvw"]   = r1(gCfg.lowVoltWarn);
    doc["hvw"]   = r1(gCfg.highVoltWarn);
    doc["tamp"]  = r1(gCfg.testAmps);
    doc["minv"]  = (gVescMotorInvert >= 0) ? gVescMotorInvert : (gCfg.motorInvert ? 1 : 0);
    doc["hrot"]  = gCfg.hudRot;
    bool staOk   = (WiFi.status() == WL_CONNECTED);
    doc["ssid"]  = staOk ? WiFi.SSID() : gApSsid;
    doc["wst"]   = staOk ? 2 : (gApReady ? 1 : 0);
    doc["wssid"] = staOk ? WiFi.SSID() : String("");
    doc["wip"]   = staOk ? WiFi.localIP().toString() : String("");
    doc["wrssi"] = staOk ? WiFi.RSSI() : 0;
    doc["apn"]   = WiFi.softAPgetStationNum();
    doc["brg"]   = gVescBridgeActive ? 1 : 0;
    doc["mode"]  = f.driveMode;
    doc["cut"]   = f.softCut ? 1 : 0;
    doc["pok"]   = gPitLastOk ? 1 : 0;
    doc["psent"] = gPitSentOk;
    doc["ptot"]  = gPitTotal;
    doc["pq"]    = static_cast<uint32_t>(gRing.count());
    doc["upm"]   = gCfg.cloudMode;
    doc["upa"]   = gCloudActive ? 1 : 0;
    doc["uph"]   = gCloudServerHold ? 1 : 0;
    doc["cok"]   = gCamReady ? 1 : 0;
    doc["cerr"]  = gCamErr;
    doc["cm"]    = gCfg.camMode;
    doc["cq"]    = gCamQuality;
    doc["cfps"]  = r1(gCamFps);
    doc["ckb"]   = r1(gCamLastBytes / 1024.0f);
    doc["hdet"]  = gHallDetectInProgress ? 1 : 0;
    doc["hst"]   = gLastHallState;
    doc["herr"]  = gLastHallErr;
    doc["heap"]  = static_cast<uint32_t>(ESP.getFreeHeap() / 1024);
    doc["mheap"] = static_cast<uint32_t>(ESP.getMinFreeHeap() / 1024);

    String out;
    serializeJson(doc, out);
    return out;
}

// ============================================================================
// Core 1 タスク: 5Hz センサー取得 ＋ 40Hz G8スロットル制御
// ============================================================================
static void controlAndTelemetryTask(void* param) {
    uint32_t lastTelemMs = 0;
    uint32_t lastDiagMs  = 0;
    float prevPowerW = 0.0f, prevIBat = 0.0f;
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

        while (SerialGPS.available()) gps.encode(SerialGPS.read());

        uint32_t now = millis();
        ThrottleFilter::Sample thr = gThrFilter.read(PIN_THROTTLE_ADC, gCfg, now);
        gLatestRawAdc = thr.rawAdc;

        float thrNorm = thr.overVol ? 0.0f : thr.norm;
        float cmdA    = 0.0f;
        bool testActive    = (!gSoftCut && gTestAmps > 0.05f && (now - gTestLastRxMs <= 450));
        bool softThrActive = (!gSoftCut && fabsf(gSoftThrNorm) > 0.01f && (now - gSoftThrLastRxMs <= 450));
        if (gSoftCut) {
            gTestAmps = 0.0f;
            gSoftThrNorm = 0.0f;
            testActive = softThrActive = false;
        }
        if (softThrActive) thrNorm = constrain(gSoftThrNorm, -1.0f, 1.0f);

        if (!gVescBridgeActive && gVescUartMutex && xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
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
                cmdA = computeThrottleCommand(thrNorm, gDriveMode, false, true, gBrk.guardActive, snap, gCfg);
                wasTestDriving = true;
                if (cmdA < 0.0f) vesc.setCurrentSigned(cmdA, -REVERSE_MAX_CURRENT_A);
                else             vesc.setCurrent(cmdA);
            } else if (wasTestDriving) {
                wasTestDriving = false;
                gTestAmps = 0.0f;
                gSoftThrNorm = 0.0f;
                vesc.setCurrent(0.0f);
            } else {
                TelemetryFrame snap;
                xSemaphoreTake(gStateMutex, portMAX_DELAY);
                snap = gLatest;
                xSemaphoreGive(gStateMutex);
                cmdA = thr.overVol ? 0.0f : computeThrottleCommand(thrNorm, gDriveMode, false, false, gBrk.guardActive, snap, gCfg);
                vesc.setCurrent(cmdA);
            }
            xSemaphoreGive(gVescUartMutex);
        }

        if (now - lastTelemMs >= TELEMETRY_INTERVAL_MS) {
            float dtSec = (lastTelemMs == 0) ? (TELEMETRY_INTERVAL_MS / 1000.0f)
                                             : ((now - lastTelemMs) / 1000.0f);
            lastTelemMs = now;

            TelemetryFrame f;
            f.tsMs         = now;
            f.driveMode    = gDriveMode;
            f.softCut      = gSoftCut;
            f.throttleNorm = thrNorm;
            f.mcuAdcVolt   = thr.volt;
            f.cmdCurrentA  = cmdA;

            VescData vd;
            bool gotVesc = false;
            if (!gVescBridgeActive && gVescUartMutex && xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(60)) == pdTRUE) {
                gotVesc = vesc.getValues(vd, 60);
                if (gotVesc && fabsf(vd.rpm) < 50.0f) {
                    if (!gMotorInvertChecked) {
                        bool liveInv = false;
                        if (vesc.getMotorInvert(liveInv, 250)) {
                            if (hasSavedMotorInvertNvs() && liveInv != gCfg.motorInvert) {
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
                    if (!gVescLimitsRead) {
                        VescLimits vl;
                        if (vesc.getLimits(vl, 250)) {
                            gLiveVescLimits = vl;
                            gVescLimitsRead = true;
                        }
                    }
                }
                xSemaphoreGive(gVescUartMutex);
            }

            // 始動時の自動ホールセンサー同定 (主電源24V以上確立＆車輪停止時に起動ごと1回のみ実行)
            static uint8_t autoHallReadyStreak = 0;
            if (!gAutoHallDone) {
                if (!gCfg.autoHall) {
                    gAutoHallDone = true;
                    gLastHallState = 4;
                } else if (gotVesc && fabsf(vd.rpm) >= 300.0f) {
                    // 既に走行開始している場合は後からの急な自動回転を防止
                    gAutoHallDone = true;
                    gLastHallState = 4;
                } else if (gotVesc && vd.inpVoltage >= HALL_DETECT_MIN_VBAT_V && fabsf(vd.rpm) < 50.0f &&
                           fabsf(thrNorm) < 0.05f && !gSoftCut && !testActive && !softThrActive &&
                           !gVescBridgeActive && !gOtaInProgress) {
                    if (++autoHallReadyStreak >= 5) {
                        gAutoHallDone = true;
                        uint8_t hTab[8] = { 0 };
                        uint8_t hErr = 255;
                        runHallDetectionFlow(true, hTab, hErr);
                    }
                } else {
                    autoHallReadyStreak = 0;
                }
            }

            if (gotVesc) {
                if (gResetTripReq) {
                    gWhOffset    = vd.wattHours;
                    gAhOffset    = vd.ampHours;
                    gTachoOffset = vd.tachometerAbs;
                    rotateRunId();
                    gResetTripReq = false;
                }
                f.vescOk   = true;
                f.vBat     = vd.inpVoltage;
                f.iBat     = vd.avgInputCurrent;
                f.iMot     = vd.avgMotorCurrent;
                f.duty     = vd.dutyCycleNow;
                f.vMot     = vd.inpVoltage * fabsf(vd.dutyCycleNow);
                f.powerW   = vd.inpVoltage * vd.avgInputCurrent;
                f.wh       = max(0.0f, vd.wattHours - gWhOffset);
                f.ah       = max(0.0f, vd.ampHours - gAhOffset);
                float mechRpm = fabsf(vd.rpm) / max(1.0f, gCfg.polePairs);
                f.speedKmh = (mechRpm * gCfg.wheelM * 60.0f) / 1000.0f;
                float wheelRevs = static_cast<float>(abs(vd.tachometerAbs - gTachoOffset)) / (6.0f * max(1.0f, gCfg.polePairs));
                f.distKm   = (wheelRevs * gCfg.wheelM) / 1000.0f;
                f.tempFet  = vd.tempMosfet;
                f.fault    = vd.faultCode;
            }

            if (gps.location.isValid() && gps.location.age() < 3000) {
                f.gpsFix      = true;
                f.lat         = gps.location.lat();
                f.lon         = gps.location.lng();
                f.gpsSpeedKmh = gps.speed.isValid() ? static_cast<float>(gps.speed.kmph()) : 0.0f;
            }
            f.sats = gps.satellites.isValid() ? gps.satellites.value() : 0;

            f.dPowerDt = (f.powerW - prevPowerW) / dtSec;
            f.dIBatDt  = (f.iBat - prevIBat) / dtSec;
            prevPowerW = f.powerW;
            prevIBat   = f.iBat;
            f.socPct   = constrain((1.0f - f.wh / max(1.0f, gCfg.capWh)) * 100.0f, 0.0f, 100.0f);

            computeSystemEfficiency(f, gCfg);

            float brkPct = 0.0f, blockTh = 0.0f;
            int brkEdge = gBrk.step(f.iBat, dtSec, gCfg, brkPct, blockTh);
            if (brkEdge > 0) {
                appendWebLog(String("[BRK] ASSIST ON theta=") + String(gBrk.theta, 0) + " / " + String(blockTh, 0));
            } else if (brkEdge < 0) {
                appendWebLog(String("[BRK] ASSIST OFF theta=") + String(gBrk.theta, 0));
            }
            f.brkTheta       = gBrk.theta;
            f.brkPct         = brkPct;
            f.brkMode        = gCfg.brkMode;
            f.brkGuardActive = gBrk.guardActive;

            if (gImuReady && M5.Imu.update()) {
                auto d = M5.Imu.getImuData();
                f.ax = d.accel.x; f.ay = d.accel.y; f.az = d.accel.z;
            }

            xSemaphoreTake(gStateMutex, portMAX_DELAY);
            gLatest = f;
            xSemaphoreGive(gStateMutex);

            // アプリ・エラー履歴の自動記録 (状態変化エッジのみ)
            static bool evInit = false, prevVescOk = false, prevOverV = false, prevLowV = false,
                        prevOverT = false, prevCut = false, prevThrOverV = false;
            static uint8_t prevFault = 0;
            bool curOverV    = f.vescOk && (f.vBat > gCfg.highVoltWarn);
            bool curLowV     = f.vescOk && (f.vBat > 5.0f && f.vBat < gCfg.lowVoltWarn);
            bool curOverT    = f.vescOk && (f.tempFet > 70.0f);
            bool curThrOverV = thr.overVol;
            auto snapCtx = [&]() -> String {
                char b[96];
                snprintf(b, sizeof(b), "Vb=%.2fV Ib=%.1fA Im=%.1fA T=%.1fC Spd=%.1fkm/h",
                         f.vBat, f.iBat, f.iMot, f.tempFet, f.speedKmh);
                return String(b);
            };
            if (!evInit) {
                evInit = true;
                prevVescOk = f.vescOk; prevFault = f.fault; prevOverV = curOverV;
                prevLowV = curLowV; prevOverT = curOverT; prevCut = f.softCut; prevThrOverV = curThrOverV;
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
                             f.mcuAdcVolt, gCfg.thrCutV);
                    recordAppEvent(curThrOverV ? 2 : 0, curThrOverV ? "THR_OVERVOLT" : "THR_VOLT_OK",
                                   String(tb) + snapCtx(), curThrOverV);
                    prevThrOverV = curThrOverV;
                }
            }

            bool movingOrActive = f.vescOk && (
                f.speedKmh >= CLOUD_ACTIVE_SPEED_KMH ||
                (f.gpsFix && f.gpsSpeedKmh >= CLOUD_ACTIVE_GPS_KMH) ||
                fabsf(f.iBat) >= CLOUD_ACTIVE_IBAT_A ||
                fabsf(f.iMot) >= CLOUD_ACTIVE_IMOT_A ||
                f.throttleNorm >= CLOUD_ACTIVE_THR ||
                f.fault != 0
            );
            if (movingOrActive) {
                gLastActivityMs = now;
                gHasActivityEver = true;
            }

            uint8_t cm = gCfg.cloudMode;
            bool autoActive = gHasActivityEver && (now - gLastActivityMs <= CLOUD_AUTO_HOLD_MS);
            bool shouldQueue = (cm == 1) || (cm == 0 && autoActive);
            gCloudActive = shouldQueue;
            if (shouldQueue) gRing.push(toCloudRow(f));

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
                    "[DIAG] VESC:%s(brg=%d) Vb=%.2fV Ib=%.2fA Im=%.2fA T=%.1fC G8=%.0f%%(%.2fV/%u) Flt=%u | CAM:%s(0x%04x) | GPS:%d(%u) | WiFi:%s(%s) IP=%s AP=%s(%u) RSSI=%d WS=%u UP=%s(%d) PIT=%lu/%lu(http=%d q=%u) HEAP=%u/%u",
                    f.vescOk ? "OK" : "NO", gVescBridgeActive ? 1 : 0,
                    f.vBat, f.iBat, f.iMot, f.tempFet, f.throttleNorm * 100.0f, f.mcuAdcVolt, static_cast<unsigned>(gLatestRawAdc), f.fault,
                    gCamReady ? "OK" : (gCamErr == ESP_ERR_NOT_SUPPORTED ? "NONE" : "ERR"), gCamPid,
                    f.gpsFix ? 1 : 0, static_cast<unsigned>(f.sats),
                    wifiSt, curSsid.c_str(), staIp.c_str(), apIp.c_str(), static_cast<unsigned>(WiFi.softAPgetStationNum()), staOk ? WiFi.RSSI() : 0,
                    static_cast<unsigned>(wsServer.connectedClients()),
                    upSt, gCloudActive ? 1 : 0,
                    static_cast<unsigned long>(gPitSentOk), static_cast<unsigned long>(gPitTotal),
                    static_cast<int>(gPitLastHttp), static_cast<unsigned>(gRing.count()),
                    static_cast<unsigned>(ESP.getFreeHeap() / 1024), static_cast<unsigned>(ESP.getMinFreeHeap() / 1024)
                );
                if (gLogMutex && xSemaphoreTake(gLogMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
                    gLastDiagLine = diagBuf;
                    xSemaphoreGive(gLogMutex);
                }
                if (Serial.availableForWrite() >= 180) Serial.println(diagBuf);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(25));
    }
}

// ============================================================================
// Core 0 タスク: Cloudflare Workers v2 バッチ送信 ＋ プレゼンス ＋ 遠隔OTA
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
    prepareForOta();
    postRemoteOtaStatus(client, http, baseUrl, otaId, "downloading", "カメラ停止・ダウンロード開始 (" + version + ")");

    String binUrl = baseUrl + proxyPath;
    appendWebLog("[R-OTA] Start " + version + " <- " + binUrl);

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
                        if (millis() - lastRxMs > 15000UL) { errMsg = "stream timeout"; break; }
                        vTaskDelay(pdMS_TO_TICKS(10));
                    }
                }
                if (errMsg.isEmpty() && written > 100000) {
                    if (Update.end(true)) ok = true;
                    else errMsg = String("end: ") + Update.errorString();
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
        appendWebLog("[R-OTA] Failed: " + errMsg);
        postRemoteOtaStatus(client, http, baseUrl, otaId, "error", "失敗: " + errMsg);
        gOtaInProgress = false;
    }
}

static void cloudUplinkTask(void* param) {
    static CloudRow batch[MAX_SEND_BATCH];
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setReuse(true);
    http.setTimeout(4000);
    bool httpReady = false;
    uint32_t lastReconnectTryMs = 0, lastPresenceMs = 0;
    bool presenceSentOnce = false;
    String lastPresenceIp;
    uint8_t failStreak = 0;

    vTaskDelay(pdMS_TO_TICKS(3000));
    while (true) {
        if (gOtaInProgress) {
            if (httpReady) { http.end(); httpReady = false; }
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
        if (WiFi.status() != WL_CONNECTED) {
            if (httpReady) { http.end(); httpReady = false; }
            presenceSentOnce = false;
            bool apBusy = (WiFi.softAPgetStationNum() > 0);
            bool inManualGrace = (gManualConnectUntilMs > 0 && static_cast<int32_t>(gManualConnectUntilMs - millis()) > 0);
            // SoftAP接続中はチャンネル固定を最優先し、未接続時も事前に短時間スキャンで対象SSIDの実在を確認してから接続試行する
            if (!gWifiScanInProgress && !gPendingWifiConnect && !gStaAttemptActive && !inManualGrace && !apBusy &&
                (millis() - lastReconnectTryMs >= 30000UL)) {
                lastReconnectTryMs = millis();
                String matchSsid, matchPass;
                if (gWifiMutex && xSemaphoreTake(gWifiMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
                    int n = WiFi.scanNetworks(false, false, false, 60);
                    if (n > 0) {
                        storeScanResults(n);
                        for (int i = 0; i < n && matchSsid.isEmpty(); ++i) {
                            String s = WiFi.SSID(i);
                            if (gActiveSsid.length() > 0 && s == gActiveSsid) {
                                matchSsid = gActiveSsid; matchPass = gActivePass;
                            } else if (!isPlaceholderWifi(gCfg.ssid.c_str()) && s == gCfg.ssid) {
                                matchSsid = gCfg.ssid; matchPass = gCfg.pass;
                            } else {
                                for (size_t k = 0; k < KNOWN_WIFI_COUNT; ++k) {
                                    if (!isPlaceholderWifi(KNOWN_WIFIS[k].ssid) && s == KNOWN_WIFIS[k].ssid) {
                                        matchSsid = KNOWN_WIFIS[k].ssid; matchPass = KNOWN_WIFIS[k].pass; break;
                                    }
                                }
                            }
                        }
                    }
                    WiFi.scanDelete();
                    if (matchSsid.length() > 0 && WiFi.softAPgetStationNum() == 0) {
                        gActiveSsid = matchSsid;
                        gActivePass = matchPass;
                        gStaAttemptActive = true;
                        WiFi.begin(gActiveSsid.c_str(), gActivePass.c_str());
                    }
                    xSemaphoreGive(gWifiMutex);
                }
                if (gStaAttemptActive) {
                    uint32_t t0 = millis();
                    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 5500) {
                        if (WiFi.softAPgetStationNum() > 0 || gOtaInProgress) break;
                        vTaskDelay(pdMS_TO_TICKS(200));
                    }
                    gStaAttemptActive = false;
                    if (WiFi.status() != WL_CONNECTED) {
                        if (gWifiMutex && xSemaphoreTake(gWifiMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
                            esp_wifi_disconnect();
                            xSemaphoreGive(gWifiMutex);
                        }
                    }
                }
            }
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        String curIp = WiFi.localIP().toString();
        uint32_t nowMs = millis();
        bool duePresence = !presenceSentOnce || (curIp != lastPresenceIp) || (nowMs - lastPresenceMs >= 60000UL);
        if (duePresence) {
            String baseUrl = buildWorkerOrigin(gCfg.url);
            if (baseUrl.length() > 8) {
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

                if (httpReady) { http.end(); httpReady = false; }
                int pCode = -1;
                String pResp;
                if (http.begin(client, baseUrl + "/api/presence")) {
                    http.addHeader("Content-Type", "application/json");
                    http.addHeader("X-KV40-Key", gCfg.key);
                    pCode = http.POST(pBody);
                    if (pCode >= 200 && pCode < 300) pResp = http.getString();
                    http.end();
                }
                if (pCode >= 200 && pCode < 300) {
                    presenceSentOnce = true;
                    lastPresenceIp = curIp;
                    lastPresenceMs = nowMs;
                    if (pResp.indexOf("\"ota\"") >= 0 && pResp.indexOf("\"proxy_path\"") >= 0) {
                        JsonDocument rdoc;
                        if (deserializeJson(rdoc, pResp) == DeserializationError::Ok && rdoc["ota"].is<JsonObject>()) {
                            String otaId  = rdoc["ota"]["id"] | "";
                            String pPath  = rdoc["ota"]["proxy_path"] | "";
                            String otaVer = rdoc["ota"]["version"] | "remote";
                            if (otaId.length() > 0 && pPath.length() > 4) {
                                bool moving = snap.vescOk && (
                                    snap.speedKmh >= CLOUD_ACTIVE_SPEED_KMH ||
                                    fabsf(snap.iMot) >= CLOUD_ACTIVE_IMOT_A ||
                                    fabsf(snap.throttleNorm) >= CLOUD_ACTIVE_THR
                                );
                                if (moving) {
                                    postRemoteOtaStatus(client, http, baseUrl, otaId, "pending", "走行中のため停車待ち");
                                } else {
                                    executeRemoteOta(client, http, baseUrl, otaId, pPath, otaVer);
                                }
                            }
                        }
                    }
                } else {
                    lastPresenceMs = (nowMs > 45000UL) ? (nowMs - 45000UL) : 0;
                }
            } else {
                presenceSentOnce = true;
                lastPresenceMs = nowMs;
            }
        }

        if (gCfg.cloudMode == 2) {
            if (httpReady) { http.end(); httpReady = false; }
            gCloudServerHold = false;
            failStreak = 0;
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        size_t queued = gRing.count();
        bool canSend = (WiFi.status() == WL_CONNECTED) && !isPlaceholderUrl(gCfg.url);
        bool readyBatch = (queued >= CLOUD_BATCH_SIZE) || (!gCloudActive && queued > 0);
        if (!canSend || !readyBatch) {
            if (!gCloudActive && queued == 0 && httpReady) { http.end(); httpReady = false; }
            vTaskDelay(pdMS_TO_TICKS(250));
            continue;
        }

        size_t n = gRing.peek(batch, min(queued, MAX_SEND_BATCH));
        if (n == 0) { vTaskDelay(pdMS_TO_TICKS(200)); continue; }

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

        bool ok = false, serverHold = false;
        int code = -1;
        if (!httpReady) httpReady = http.begin(client, gCfg.url);
        if (httpReady) {
            http.addHeader("Content-Type", "application/json");
            http.addHeader("X-KV40-Key", gCfg.key);
            code = http.POST(payload);
            ok = (code >= 200 && code < 300);
            if (ok) {
                String resp = http.getString();
                serverHold = (resp.indexOf("\"daily_limit\"") >= 0 || resp.indexOf("\"mode_off\"") >= 0);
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
            gRing.consume(n);
            vTaskDelay(pdMS_TO_TICKS(serverHold ? 5000 : 100));
        } else {
            gPitLastOk = false;
            if (failStreak < 5) failStreak++;
            vTaskDelay(pdMS_TO_TICKS(min<uint32_t>(30000UL, 2000UL << (failStreak - 1))));
        }
    }
}

// ============================================================================
// WebSocket コマンド受信
// ============================================================================
static void onWsEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t length) {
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
            gTestAmps = constrain(doc["amps"] | gCfg.testAmps, 0.0f, TEST_DRIVE_MAX_A);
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
            float v = constrain(doc["val"] | 0.0f, -1.0f, 1.0f);
            gSoftThrNorm = v;
            gSoftThrLastRxMs = millis();
            if (fabsf(v) <= 0.01f && gVescUartMutex && xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
                vesc.setCurrent(0.0f);
                xSemaphoreGive(gVescUartMutex);
            }
        }
    } else if (strcmp(cmd, "reset_trip") == 0) {
        gResetTripReq = true;
    } else if (strcmp(cmd, "cam_mode") == 0) {
        applyCamPreset(static_cast<uint8_t>(doc["val"] | 0));
    } else if (strcmp(cmd, "cloud_mode") == 0) {
        uint8_t nextMode = static_cast<uint8_t>(doc["val"] | 0) % 3;
        gCfg.cloudMode = nextMode;
        saveNvsUChar("cmode", nextMode);
        if (nextMode == 2) { gCloudActive = false; gRing.clear(); }
    } else if (strcmp(cmd, "brk_mode") == 0) {
        uint8_t nextMode = ((doc["val"] | 0) != 0) ? 1 : 0;
        gCfg.brkMode = nextMode;
        if (nextMode == 0) gBrk.guardActive = false;
        saveNvsUChar("bmode", nextMode);
        appendWebLog(String("[BRK] Assist ") + (nextMode ? "ON" : "OFF"));
    } else if (strcmp(cmd, "brk_safety") == 0) {
        float nextSafe = constrain(doc["val"] | gCfg.brkSafety, 0.50f, 1.25f);
        gCfg.brkSafety = nextSafe;
        gPendingBrkSafeAtMs = millis() + 1500; // 連打時のNVSフラッシュ摩耗を防ぐ遅延書込
    } else if (strcmp(cmd, "brk_reset") == 0) {
        gBrk.reset();
    }
}

// ============================================================================
// Setup & Loop
// ============================================================================
void setup() {
    Serial.begin(115200);
    delay(300);
    esp_log_level_set("cam_hal", ESP_LOG_NONE);
    Serial.println("\n=== KV-40 VESC Telemetry & Control Boot ===");

    loadConfigNvs(gCfg);
    loadPresetsNvs(gPresets);
    applyCamPreset(gCfg.camMode);
    rotateRunId();

    gStateMutex    = xSemaphoreCreateMutex();
    gVescUartMutex = xSemaphoreCreateMutex();
    gLogMutex      = xSemaphoreCreateMutex();
    gWifiMutex     = xSemaphoreCreateMutex();
    gRing.init();
    appendWebLog("[BOOT] KV-40 " FW_VERSION " started");

    // ボード自動判別: M5AtomS3R(無印/LCD有)はカメラピンへ一切触れず、M12のみカメラ初期化
    initM5Base();
    if (gHasDisplay) {
        gCamReady = false;
        gCamErr   = ESP_ERR_NOT_SUPPORTED;
        if (!M5.In_I2C.isEnabled()) M5.In_I2C.begin(I2C_NUM_1, PIN_IMU_SDA, PIN_IMU_SCL);
        M5.Imu.begin(&M5.In_I2C, gBoard);
        gImuReady = M5.Imu.isEnabled();
        appendWebLog(String("[BOARD] M5AtomS3R (No-Cam/LCD) IMU=") + (gImuReady ? "OK" : "NG"));
    } else {
        // M5AtomS3R M12 カメラ・IMU共存起動シーケンス (I2C_NUM_1=カメラ, I2C_NUM_0=BMI270)
        pinMode(CAM_PIN_POWER, OUTPUT);
        digitalWrite(CAM_PIN_POWER, LOW);
        delay(500);
        initCameraOnly();
        delay(100);
        initImuOnI2c0();
        delay(100);
        appendWebLog(String("[BOARD] M5AtomS3R Cam/Ext CAM=") + (gCamReady ? "OK" : "NG") + " IMU=" + (gImuReady ? "OK" : "NG"));
    }

    SerialGPS.begin(GPS_BAUD, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
    SerialVesc.setRxBufferSize(2048);
    SerialVesc.setTxBufferSize(1024);
    SerialVesc.begin(VESC_BAUD, SERIAL_8N1, PIN_VESC_RX, PIN_VESC_TX);
    vesc.begin(&SerialVesc);

    analogReadResolution(12);
    pinMode(PIN_THROTTLE_ADC, INPUT);

    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(false);
    WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t) {
        if (event == ARDUINO_EVENT_WIFI_AP_START) {
            gApStartFired = true;
        } else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
            if (!gStaAttemptActive) esp_wifi_disconnect();
        } else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
            gStaAttemptActive = false;
            gStaConnectDeadlineMs = 0;
            esp_wifi_set_ps(WIFI_PS_NONE);
        }
    });

    int nScan = WiFi.scanNetworks(false, false, false, 90);
    storeScanResults(nScan);
    String scannedSsids[32];
    int scannedCount = min(max(nScan, 0), 32);
    for (int i = 0; i < scannedCount; ++i) scannedSsids[i] = WiFi.SSID(i);
    WiFi.scanDelete();

    auto isScanned = [&](const String& target) -> bool {
        for (int i = 0; i < scannedCount; ++i) if (scannedSsids[i] == target) return true;
        return false;
    };

    String candSsid[KNOWN_WIFI_COUNT + 2], candPass[KNOWN_WIFI_COUNT + 2];
    size_t candCount = 0;
    auto pushCand = [&](const String& s, const String& p) {
        if (s.isEmpty() || isPlaceholderWifi(s.c_str()) || candCount >= KNOWN_WIFI_COUNT + 2) return;
        for (size_t k = 0; k < candCount; ++k) if (candSsid[k] == s && candPass[k] == p) return;
        candSsid[candCount] = s;
        candPass[candCount] = p;
        candCount++;
    };
    if (isScanned(gCfg.ssid)) pushCand(gCfg.ssid, gCfg.pass);
    for (size_t i = 0; i < KNOWN_WIFI_COUNT; ++i) {
        if (isScanned(KNOWN_WIFIS[i].ssid)) pushCand(KNOWN_WIFIS[i].ssid, KNOWN_WIFIS[i].pass);
    }

    bool staConnected = false;
    for (size_t c = 0; c < candCount; ++c) {
        gActiveSsid = candSsid[c];
        gActivePass = candPass[c];
        gStaAttemptActive = true;
        WiFi.begin(gActiveSsid.c_str(), gActivePass.c_str());
        uint32_t t0 = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - t0 < 6500) delay(200);
        gStaAttemptActive = false;
        if (WiFi.status() == WL_CONNECTED) { staConnected = true; break; }
        esp_wifi_disconnect();
        WiFi.disconnect(false);
        delay(100);
    }
    if (!staConnected) {
        esp_wifi_disconnect();
        gActiveSsid = isPlaceholderWifi(gCfg.ssid.c_str()) ? String("") : gCfg.ssid;
        gActivePass = gCfg.pass;
    }

    gApSsid   = buildApSsid(gCfg.veh);
    gMdnsHost = buildMdnsHost(gCfg.veh);
    gApReady  = startReliableSoftAp(gApSsid, FALLBACK_AP_PASS);
    delay(100);

    wifi_config_t apRead = {};
    uint8_t curPri = 0;
    wifi_second_chan_t curSec = WIFI_SECOND_CHAN_NONE;
    wifi_mode_t curMode = WIFI_MODE_NULL;
    esp_wifi_get_mode(&curMode);
    esp_wifi_get_config(WIFI_IF_AP, &apRead);
    esp_wifi_get_channel(&curPri, &curSec);
    gNetReady = staConnected || gApReady;
    appendWebLog(String("[AP-CHK] mode=") + String(static_cast<int>(curMode)) +
                 " start=" + (gApStartFired ? "1" : "0") +
                 " ssid=" + reinterpret_cast<const char*>(apRead.ap.ssid) +
                 " len=" + String(apRead.ap.ssid_len) +
                 " apCh=" + String(apRead.ap.channel) +
                 " rfCh=" + String(curPri) + "/" + String(static_cast<int>(curSec)) +
                 " auth=" + String(static_cast<int>(apRead.ap.authmode)));
    appendWebLog(staConnected
        ? ("[WiFi] STA " + gActiveSsid + " IP=" + WiFi.localIP().toString() + " | AP=" + gApSsid)
        : ("[WiFi] STA Offline | AP=" + gApSsid + " (" + WiFi.softAPIP().toString() + ")"));

    if (MDNS.begin(gMdnsHost.c_str())) {
        MDNS.addService("http", "tcp", 80);
        MDNS.addService("vesc", "tcp", VESC_TCP_PORT);
    }

    startCameraStreamServer();

    auto isApClient = []() -> bool {
        return gApReady && (httpServer.client().localIP() == WiFi.softAPIP());
    };
    auto sendJson = [](int code, const String& body) {
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        httpServer.send(code, "application/json", body);
    };

    httpServer.on("/", HTTP_GET, [isApClient]() {
        httpServer.send_P(200, "text/html", isApClient() ? HUD_HTML : DEV_HTML);
    });
    httpServer.on("/rider", HTTP_GET, []() { httpServer.send_P(200, "text/html", HUD_HTML); });
    httpServer.on("/dev",   HTTP_GET, []() { httpServer.send_P(200, "text/html", DEV_HTML); });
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
            "{\"id\":\"/\",\"name\":\"KV-40 RIDER HUD\",\"short_name\":\"KV-40 HUD\","
            "\"start_url\":\"/\",\"scope\":\"/\",\"display\":\"standalone\",\"orientation\":\"landscape\","
            "\"background_color\":\"#0b0f14\",\"theme_color\":\"#0b0f14\","
            "\"icons\":[{\"src\":\"/icon-rider.png\",\"sizes\":\"192x192\",\"type\":\"image/png\"}]}");
    });
    httpServer.on("/manifest-dev.json", HTTP_GET, []() {
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        String m = String("{\"id\":\"/dev\",\"name\":\"") + gCfg.veh + " 開発者モード\",\"short_name\":\"" + gCfg.veh + " DEV\","
                   "\"start_url\":\"/dev\",\"scope\":\"/\",\"display\":\"standalone\","
                   "\"background_color\":\"#0b0f14\",\"theme_color\":\"#0b0f14\","
                   "\"icons\":[{\"src\":\"/icon-dev.png\",\"sizes\":\"192x192\",\"type\":\"image/png\"}]}";
        httpServer.send(200, "application/manifest+json", m);
    });
    httpServer.on("/jpg", HTTP_GET, []() {
        if (!gCamReady) { httpServer.send(503, "text/plain", "Camera not ready"); return; }
        camera_fb_t* fb = nullptr;
        uint8_t* jpgBuf = nullptr;
        size_t jpgLen = 0;
        bool needFree = false;
        if (!captureJpegFrame(fb, jpgBuf, jpgLen, needFree)) {
            httpServer.send(500, "text/plain", "Capture failed");
            return;
        }
        static uint32_t lastSnapMs = 0;
        updateCamFps(lastSnapMs, millis());
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        httpServer.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
        httpServer.send_P(200, "image/jpeg", reinterpret_cast<const char*>(jpgBuf), jpgLen);
        if (needFree && jpgBuf) free(jpgBuf);
        esp_camera_fb_return(fb);
    });
    httpServer.on("/api/config", HTTP_GET, [sendJson]() {
        JsonDocument doc;
        doc["ssid"]         = gCfg.ssid;
        doc["pass"]         = gCfg.pass;
        doc["url"]          = gCfg.url;
        doc["key"]          = gCfg.key;
        doc["veh"]          = gCfg.veh;
        doc["wheel"]        = gCfg.wheelM;
        doc["pole"]         = gCfg.polePairs;
        doc["cap"]          = gCfg.capWh;
        doc["rpack"]        = r2(gCfg.rpackOhm);
        doc["brkMode"]      = gCfg.brkMode;
        doc["brkHoldA"]     = r2(gCfg.brkHoldA);
        doc["brkTauS"]      = r1(gCfg.brkTauS);
        doc["brkTrip"]      = r1(gCfg.brkTrip);
        doc["brkSafety"]    = r2(gCfg.brkSafety);
        doc["cloudMode"]    = gCfg.cloudMode;
        doc["camVflip"]     = gCfg.camVflip;
        doc["camHmirror"]   = gCfg.camHmirror;
        doc["camMode"]      = gCfg.camMode;
        doc["camQ"]         = gCfg.camQuality;
        doc["camDelay"]     = gCfg.camDelayMs;
        doc["thrCutV"]      = r2(gCfg.thrCutV);
        doc["thrMin"]       = gCfg.thrMin;
        doc["thrMax"]       = gCfg.thrMax;
        doc["lowVoltWarn"]  = gCfg.lowVoltWarn;
        doc["highVoltWarn"] = gCfg.highVoltWarn;
        doc["ecoA"]         = gCfg.modeMaxA[0];
        doc["normA"]        = gCfg.modeMaxA[1];
        doc["fullA"]        = gCfg.modeMaxA[2];
        doc["thrDeadband"]  = gCfg.thrDeadband;
        doc["testAmps"]     = gCfg.testAmps;
        doc["motorInvert"]  = (gVescMotorInvert >= 0) ? (gVescMotorInvert != 0) : gCfg.motorInvert;
        doc["autoHall"]     = gCfg.autoHall;
        doc["hallState"]    = gLastHallState;
        doc["hallErr"]      = gLastHallErr;
        JsonArray harr = doc["hallTable"].to<JsonArray>();
        for (int i = 0; i < 8; ++i) harr.add(gLastHallTable[i]);
        doc["hudRot"]       = gCfg.hudRot;
        doc["activePreset"] = gCfg.activePreset;
        if (!gVescLimitsRead && !gVescBridgeActive && gVescUartMutex &&
            xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(180)) == pdTRUE) {
            VescLimits vl;
            if (vesc.getLimits(vl, 250)) { gLiveVescLimits = vl; gVescLimitsRead = true; }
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
        doc["ip"]           = staOk ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
        doc["staConnected"] = staOk;
        doc["staSsid"]      = staOk ? WiFi.SSID() : String("");
        doc["staIp"]        = staOk ? WiFi.localIP().toString() : String("");
        doc["staRssi"]      = staOk ? WiFi.RSSI() : 0;
        doc["apSsid"]       = gApSsid;
        doc["apIp"]         = WiFi.softAPIP().toString();
        doc["apClients"]    = WiFi.softAPgetStationNum();
        doc["mac"]          = WiFi.macAddress();
        doc["vescPort"]     = VESC_TCP_PORT;
        String out;
        serializeJson(doc, out);
        sendJson(200, out);
    });
    httpServer.on("/api/wifi/scan", HTTP_GET, [sendJson]() {
        if (gOtaInProgress) { sendJson(409, "{\"ok\":false,\"msg\":\"OTA中\"}"); return; }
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
            } else if (gWifiMutex && xSemaphoreTake(gWifiMutex, pdMS_TO_TICKS(300)) == pdTRUE) {
                gWifiScanInProgress = true;
                WiFi.scanNetworks(true, false, false, 120);
                xSemaphoreGive(gWifiMutex);
                scanning = true;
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
        sendJson(200, out);
    });
    httpServer.on("/api/wifi/connect", HTTP_POST, [sendJson]() {
        if (gOtaInProgress) { sendJson(409, "{\"ok\":false,\"msg\":\"OTA中\"}"); return; }
        JsonDocument doc;
        if (deserializeJson(doc, httpServer.arg("plain")) != DeserializationError::Ok) {
            sendJson(400, "{\"ok\":false,\"msg\":\"Invalid JSON\"}");
            return;
        }
        String ssid = doc["ssid"] | "", pass = doc["pass"] | "";
        ssid.trim();
        if (ssid.isEmpty()) { sendJson(400, "{\"ok\":false,\"msg\":\"SSIDが空です\"}"); return; }
        gCfg.ssid = ssid;
        gCfg.pass = pass;
        saveConfigNvs(gCfg);
        gPendingWifiSsid      = ssid;
        gPendingWifiPass      = pass;
        gPendingWifiAtMs      = millis() + 300;
        gManualConnectUntilMs = millis() + 12000;
        gPendingWifiConnect   = true;
        appendWebLog("[WiFi] Queued STA connect: " + ssid);

        JsonDocument res;
        res["ok"] = true; res["pending"] = true; res["ssid"] = ssid;
        res["apIp"] = WiFi.softAPIP().toString();
        res["msg"]  = "保存完了。STA切替を開始します...";
        String out;
        serializeJson(res, out);
        sendJson(200, out);
    });
    httpServer.on("/api/config", HTTP_POST, [sendJson]() {
        JsonDocument doc;
        if (deserializeJson(doc, httpServer.arg("plain")) != DeserializationError::Ok) {
            sendJson(400, "{\"ok\":false}");
            return;
        }
        RuntimeConfig nc = gCfg;
        if (doc["ssid"].is<const char*>())   nc.ssid         = doc["ssid"].as<String>();
        if (doc["pass"].is<const char*>())   nc.pass         = doc["pass"].as<String>();
        if (doc["url"].is<const char*>())    nc.url          = doc["url"].as<String>();
        if (doc["key"].is<const char*>())    nc.key          = doc["key"].as<String>();
        if (doc["veh"].is<const char*>())    nc.veh          = doc["veh"].as<String>();
        if (doc["wheel"].is<float>())        nc.wheelM       = doc["wheel"].as<float>();
        if (doc["pole"].is<float>())         nc.polePairs    = doc["pole"].as<float>();
        if (doc["cap"].is<float>())          nc.capWh        = doc["cap"].as<float>();
        if (doc["rpack"].is<float>())        nc.rpackOhm     = doc["rpack"].as<float>();
        if (doc["brkMode"].is<int>())        nc.brkMode      = doc["brkMode"].as<int>();
        if (doc["brkHoldA"].is<float>())     nc.brkHoldA     = doc["brkHoldA"].as<float>();
        if (doc["brkTauS"].is<float>())      nc.brkTauS      = doc["brkTauS"].as<float>();
        if (doc["brkTrip"].is<float>())      nc.brkTrip      = doc["brkTrip"].as<float>();
        if (doc["brkSafety"].is<float>())    nc.brkSafety    = doc["brkSafety"].as<float>();
        if (doc["cloudMode"].is<int>())      nc.cloudMode    = doc["cloudMode"].as<int>();
        if (doc["camVflip"].is<bool>())      nc.camVflip     = doc["camVflip"].as<bool>();
        if (doc["camHmirror"].is<bool>())    nc.camHmirror   = doc["camHmirror"].as<bool>();
        if (doc["camMode"].is<int>())        nc.camMode      = doc["camMode"].as<int>();
        if (doc["camQ"].is<int>())           nc.camQuality   = doc["camQ"].as<int>();
        if (doc["camDelay"].is<int>())       nc.camDelayMs   = doc["camDelay"].as<int>();
        if (doc["thrCutV"].is<float>())      nc.thrCutV      = doc["thrCutV"].as<float>();
        if (doc["thrMin"].is<int>())         nc.thrMin       = doc["thrMin"].as<int>();
        if (doc["thrMax"].is<int>())         nc.thrMax       = doc["thrMax"].as<int>();
        if (doc["lowVoltWarn"].is<float>())  nc.lowVoltWarn  = doc["lowVoltWarn"].as<float>();
        if (doc["highVoltWarn"].is<float>()) nc.highVoltWarn = doc["highVoltWarn"].as<float>();
        if (doc["ecoA"].is<float>())         nc.modeMaxA[0]  = doc["ecoA"].as<float>();
        if (doc["normA"].is<float>())        nc.modeMaxA[1]  = doc["normA"].as<float>();
        if (doc["fullA"].is<float>())        nc.modeMaxA[2]  = doc["fullA"].as<float>();
        if (doc["thrDeadband"].is<float>())  nc.thrDeadband  = doc["thrDeadband"].as<float>();
        if (doc["testAmps"].is<float>())     nc.testAmps     = doc["testAmps"].as<float>();
        if (doc["autoHall"].is<bool>())      nc.autoHall     = doc["autoHall"].as<bool>();
        if (doc["hudRot"].is<int>())         nc.hudRot       = doc["hudRot"].as<int>();
        bool minvChanged = false;
        if (doc["motorInvert"].is<bool>()) {
            bool reqInv = doc["motorInvert"].as<bool>();
            minvChanged = (reqInv != nc.motorInvert) || (gVescMotorInvert >= 0 && (gVescMotorInvert != 0) != reqInv);
            nc.motorInvert = reqInv;
        }
        sanitizeConfig(nc);
        saveConfigNvs(nc);
        bool vescMinvSynced = true;
        if (minvChanged && !gVescBridgeActive && gVescUartMutex &&
            xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(300)) == pdTRUE) {
            vescMinvSynced = vesc.setMotorInvert(nc.motorInvert, 450);
            if (vescMinvSynced) gVescMotorInvert = nc.motorInvert ? 1 : 0;
            xSemaphoreGive(gVescUartMutex);
        }
        sendJson(200, vescMinvSynced ? "{\"ok\":true,\"vescSynced\":true}" : "{\"ok\":true,\"vescSynced\":false}");
        delay(400);
        ESP.restart();
    });
    httpServer.on("/api/config/reset", HTTP_POST, [sendJson]() {
        clearAllConfigNvs();
        sendJson(200, "{\"ok\":true}");
        delay(400);
        ESP.restart();
    });
    httpServer.on("/api/breaker", HTTP_OPTIONS, []() {
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        httpServer.sendHeader("Access-Control-Allow-Methods", "POST, OPTIONS");
        httpServer.sendHeader("Access-Control-Allow-Headers", "Content-Type");
        httpServer.send(204, "text/plain", "");
    });
    httpServer.on("/api/breaker", HTTP_POST, [sendJson]() {
        JsonDocument doc;
        if (deserializeJson(doc, httpServer.arg("plain")) != DeserializationError::Ok) {
            sendJson(400, "{\"ok\":false,\"msg\":\"Invalid JSON\"}");
            return;
        }
        if (doc["brkMode"].is<int>())     gCfg.brkMode   = doc["brkMode"].as<int>();
        if (doc["brkHoldA"].is<float>())  gCfg.brkHoldA  = doc["brkHoldA"].as<float>();
        if (doc["brkTauS"].is<float>())   gCfg.brkTauS   = doc["brkTauS"].as<float>();
        if (doc["brkTrip"].is<float>())   gCfg.brkTrip   = doc["brkTrip"].as<float>();
        if (doc["brkSafety"].is<float>()) gCfg.brkSafety = doc["brkSafety"].as<float>();
        if (doc["rpack"].is<float>())     gCfg.rpackOhm  = doc["rpack"].as<float>();
        sanitizeConfig(gCfg);
        if (doc["resetTheta"].is<bool>() && doc["resetTheta"].as<bool>()) gBrk.reset();
        if (gCfg.brkMode == 0) gBrk.guardActive = false;
        gPendingBrkSafeAtMs = 0;
        saveConfigNvs(gCfg);
        appendWebLog(String("[BRK] Applied: mode=") + String(gCfg.brkMode) +
                     " hold=" + String(gCfg.brkHoldA, 1) + "A tau=" + String(gCfg.brkTauS, 1) +
                     "s trip=" + String(gCfg.brkTrip, 0) + " safe=" + String(gCfg.brkSafety * 100.0f, 0) +
                     "% rpack=" + String(gCfg.rpackOhm, 2));
        JsonDocument res;
        res["ok"] = true; res["brkMode"] = gCfg.brkMode; res["brkHoldA"] = r2(gCfg.brkHoldA);
        res["brkTauS"] = r1(gCfg.brkTauS); res["brkTrip"] = r1(gCfg.brkTrip);
        res["brkSafety"] = r2(gCfg.brkSafety); res["rpack"] = r2(gCfg.rpackOhm);
        String out;
        serializeJson(res, out);
        sendJson(200, out);
    });
    httpServer.on("/api/preset/apply", HTTP_POST, [sendJson]() {
        JsonDocument doc;
        if (deserializeJson(doc, httpServer.arg("plain")) != DeserializationError::Ok) {
            sendJson(400, "{\"ok\":false,\"msg\":\"Invalid JSON\"}");
            return;
        }
        TelemetryFrame snap;
        xSemaphoreTake(gStateMutex, portMAX_DELAY);
        snap = gLatest;
        xSemaphoreGive(gStateMutex);
        if (snap.vescOk && snap.speedKmh > 1.0f) {
            sendJson(409, "{\"ok\":false,\"msg\":\"停車中に切り替えてください\"}");
            return;
        }

        size_t slot = constrain(doc["slot"] | 0, 0, static_cast<int>(PRESET_COUNT - 1));
        PowerPreset pr = gPresets[slot];
        if (doc["name"].is<const char*>())  pr.name        = doc["name"].as<String>();
        if (doc["vescMotA"].is<float>())    pr.vescMotA    = doc["vescMotA"].as<float>();
        if (doc["vescBatA"].is<float>())    pr.vescBatA    = doc["vescBatA"].as<float>();
        if (doc["cutEndV"].is<float>())     pr.cutEndV     = doc["cutEndV"].as<float>();
        if (doc["cutStartV"].is<float>())   pr.cutStartV   = doc["cutStartV"].as<float>();
        if (doc["lowVoltWarn"].is<float>()) pr.lowVoltWarn = doc["lowVoltWarn"].as<float>();
        if (doc["ecoA"].is<float>())        pr.ecoA        = doc["ecoA"].as<float>();
        if (doc["normA"].is<float>())       pr.normA       = doc["normA"].as<float>();
        if (doc["fullA"].is<float>())       pr.fullA       = doc["fullA"].as<float>();
        sanitizePreset(pr, DEFAULT_PRESETS[slot].name);
        if (doc["saveSlot"] | false) savePresetSlotNvs(gPresets, slot, pr);

        gCfg.activePreset = static_cast<uint8_t>(slot);
        gCfg.lowVoltWarn  = pr.lowVoltWarn;
        gCfg.modeMaxA[0]  = pr.ecoA;
        gCfg.modeMaxA[1]  = pr.normA;
        gCfg.modeMaxA[2]  = pr.fullA;
        saveConfigNvs(gCfg);

        VescLimits targetLim;
        targetLim.lCurrentMax   = pr.vescMotA;
        targetLim.lInCurrentMax = pr.vescBatA;
        targetLim.cutStartV     = pr.cutStartV;
        targetLim.cutEndV       = pr.cutEndV;
        bool vescOk = false;
        if (!gVescBridgeActive && gVescUartMutex) {
            gTestAmps = 0.0f;
            gSoftThrNorm = 0.0f;
            if (xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
                vescOk = vesc.setLimits(targetLim, 500);
                if (vescOk) { gLiveVescLimits = targetLim; gVescLimitsRead = true; }
                xSemaphoreGive(gVescUartMutex);
            }
        }
        JsonDocument res;
        res["ok"] = true; res["vescSynced"] = vescOk; res["slot"] = slot; res["name"] = pr.name;
        String out;
        serializeJson(res, out);
        appendWebLog(String("[PRESET] slot=") + String(slot) + " (" + pr.name + ") vesc=" + (vescOk ? "OK" : "NG"));
        sendJson(200, out);
    });
    httpServer.on("/api/reboot", HTTP_POST, [sendJson]() {
        sendJson(200, "{\"ok\":true}");
        delay(300);
        ESP.restart();
    });
    httpServer.on("/api/vesc/auto_hall", HTTP_POST, [sendJson]() {
        JsonDocument doc;
        if (deserializeJson(doc, httpServer.arg("plain")) != DeserializationError::Ok) {
            sendJson(400, "{\"ok\":false}");
            return;
        }
        bool en = doc["autoHall"] | true;
        gCfg.autoHall = en;
        saveNvsBool("ahall", en);
        appendWebLog(String("[VESC] Auto Hall on boot=") + (en ? "ON" : "OFF"));
        sendJson(200, en ? "{\"ok\":true,\"autoHall\":true}" : "{\"ok\":true,\"autoHall\":false}");
    });
    httpServer.on("/api/vesc/detect_hall", HTTP_POST, [sendJson]() {
        if (gVescBridgeActive || gOtaInProgress || gHallDetectInProgress) {
            sendJson(409, "{\"ok\":false,\"msg\":\"VESC通信中または同定実行中です\"}");
            return;
        }
        TelemetryFrame snap;
        xSemaphoreTake(gStateMutex, portMAX_DELAY);
        snap = gLatest;
        xSemaphoreGive(gStateMutex);
        if (!snap.vescOk) {
            sendJson(503, "{\"ok\":false,\"msg\":\"VESC未接続(電源を確認してください)\"}");
            return;
        }
        if (snap.vBat < HALL_DETECT_MIN_VBAT_V) {
            sendJson(409, "{\"ok\":false,\"msg\":\"主電池(24V以上)を接続してから実行してください\"}");
            return;
        }
        if (snap.speedKmh > 1.0f) {
            sendJson(409, "{\"ok\":false,\"msg\":\"車輪が停止してから実行してください\"}");
            return;
        }
        gAutoHallDone = true;
        uint8_t hallTab[8] = { 0 };
        uint8_t hallErr = 255;
        bool ok = runHallDetectionFlow(false, hallTab, hallErr);
        JsonDocument resDoc;
        resDoc["ok"]  = ok;
        resDoc["err"] = hallErr;
        JsonArray arr = resDoc["hall"].to<JsonArray>();
        for (int i = 0; i < 8; ++i) arr.add(hallTab[i]);
        if (!ok) {
            resDoc["msg"] = (hallErr != 0 && hallErr != 255) ? "ホールセンサー検出エラー(後輪の浮き・配線を確認)" : "VESC応答タイムアウト";
        }
        String out;
        serializeJson(resDoc, out);
        sendJson(ok ? 200 : 500, out);
    });
    httpServer.on("/logs", HTTP_GET, []() {
        String out;
        if (gLogMutex && xSemaphoreTake(gLogMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            out = gWebLog;
            if (gLastDiagLine.length() > 0) out += "\n--- LATEST DIAG ---\n" + gLastDiagLine + "\n";
            xSemaphoreGive(gLogMutex);
        }
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        httpServer.send(200, "text/plain; charset=utf-8", out);
    });
    httpServer.on("/api/events", HTTP_GET, [sendJson]() {
        JsonDocument doc;
        doc["nowMs"] = millis();
        JsonArray arr = doc["events"].to<JsonArray>();
        if (gLogMutex && xSemaphoreTake(gLogMutex, pdMS_TO_TICKS(80)) == pdTRUE) {
            size_t start = (gAppEventHead + APP_EVENT_CAP - gAppEventCount) % APP_EVENT_CAP;
            for (size_t i = 0; i < gAppEventCount; ++i) {
                const AppEventEntry& e = gAppEvents[(start + i) % APP_EVENT_CAP];
                JsonObject o = arr.add<JsonObject>();
                o["ts"] = e.tsMs; o["lv"] = e.level; o["cd"] = e.code; o["msg"] = e.detail;
            }
            xSemaphoreGive(gLogMutex);
        }
        String out;
        serializeJson(doc, out);
        sendJson(200, out);
    });
    httpServer.on("/api/events/clear", HTTP_POST, [sendJson]() {
        if (gLogMutex && xSemaphoreTake(gLogMutex, pdMS_TO_TICKS(80)) == pdTRUE) {
            gAppEventHead = gAppEventCount = 0;
            xSemaphoreGive(gLogMutex);
        }
        sendJson(200, "{\"ok\":true}");
    });
    httpServer.on("/update", HTTP_GET, []() {
        httpServer.sendHeader("Location", "/dev#tools");
        httpServer.send(302, "text/plain", "Redirecting to /dev#tools");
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
                prepareForOta();
                gOtaError = "";
                appendWebLog("[OTA] Start: " + upload.filename);
                if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) gOtaError = Update.errorString();
            } else if (upload.status == UPLOAD_FILE_WRITE) {
                if (gOtaError.isEmpty() && Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
                    gOtaError = Update.errorString();
                }
            } else if (upload.status == UPLOAD_FILE_END) {
                if (gOtaError.isEmpty()) {
                    if (Update.end(true)) appendWebLog("[OTA] Success bytes=" + String(upload.totalSize));
                    else gOtaError = Update.errorString();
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

    xTaskCreatePinnedToCore(controlAndTelemetryTask, "ctrl_telem", 8192,  nullptr, 3, nullptr, 1);
    xTaskCreatePinnedToCore(cloudUplinkTask,         "cloud_up",   12288, nullptr, 1, nullptr, 0);
}

void loop() {
    httpServer.handleClient();
    wsServer.loop();

    uint32_t now = millis();
    if (gOtaRebootAtMs > 0 && now >= gOtaRebootAtMs) ESP.restart();

    if (gPendingBrkSafeAtMs > 0 && static_cast<int32_t>(now - gPendingBrkSafeAtMs) >= 0) {
        gPendingBrkSafeAtMs = 0;
        saveNvsFloat("bsafe", gCfg.brkSafety);
        appendWebLog(String("[BRK] Safety saved=") + String(gCfg.brkSafety * 100.0f, 0) + "%");
    }

    if (gPendingWifiConnect && static_cast<int32_t>(now - gPendingWifiAtMs) >= 0) {
        gPendingWifiConnect = false;
        if (gWifiMutex && xSemaphoreTake(gWifiMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
            gActiveSsid = gPendingWifiSsid;
            gActivePass = gPendingWifiPass;
            gStaAttemptActive = true;
            gStaConnectDeadlineMs = now + 10000UL;
            esp_wifi_disconnect();
            WiFi.begin(gActiveSsid.c_str(), gActivePass.c_str());
            xSemaphoreGive(gWifiMutex);
        }
    }
    if (gStaConnectDeadlineMs > 0 && static_cast<int32_t>(now - gStaConnectDeadlineMs) >= 0) {
        gStaConnectDeadlineMs = 0;
        gStaAttemptActive = false;
        if (WiFi.status() != WL_CONNECTED) {
            if (gWifiMutex && xSemaphoreTake(gWifiMutex, pdMS_TO_TICKS(300)) == pdTRUE) {
                esp_wifi_disconnect();
                xSemaphoreGive(gWifiMutex);
            }
            appendWebLog("[WiFi] STA connect timeout -> SoftAP channel locked");
        }
    }

    if (!gOtaConfirmed && gNetReady && gHttpReady && now > 10000) {
        gOtaConfirmed = true;
        esp_ota_mark_app_valid_cancel_rollback();
        appendWebLog("[OTA] Firmware confirmed");
    }

    // VESC Tool 用 透過 TCP <-> UART2 ブリッジ (Port 65102)
    bool bridgeBusy = false;
    if (!gOtaInProgress) {
        if (vescTcpServer.hasClient()) {
            if (vescTcpClient && vescTcpClient.connected()) vescTcpClient.stop();
            vescTcpClient = vescTcpServer.available();
            if (vescTcpClient) {
                vescTcpClient.setNoDelay(true);
                gVescBridgeActive = true;
                gTestAmps = 0.0f;
                appendWebLog("[BRIDGE] Connected: " + vescTcpClient.remoteIP().toString());
            }
        }
        if (gVescBridgeActive) {
            if (!vescTcpClient || !vescTcpClient.connected()) {
                if (vescTcpClient) vescTcpClient.stop();
                gVescBridgeActive = false;
                appendWebLog("[BRIDGE] Disconnected");
            } else if (gVescUartMutex && xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
                uint8_t buf[512];
                for (int round = 0; round < 4; ++round) {
                    bool moved = false;
                    int nTcp = vescTcpClient.available();
                    if (nTcp > 0) {
                        int nRead = vescTcpClient.read(buf, min(nTcp, static_cast<int>(sizeof(buf))));
                        if (nRead > 0) { SerialVesc.write(buf, nRead); bridgeBusy = moved = true; }
                    }
                    int nUart = SerialVesc.available();
                    if (nUart > 0) {
                        int nRead = SerialVesc.readBytes(buf, min(nUart, static_cast<int>(sizeof(buf))));
                        if (nRead > 0) { vescTcpClient.write(buf, nRead); bridgeBusy = moved = true; }
                    }
                    if (!moved) break;
                }
                xSemaphoreGive(gVescUartMutex);
            }
        }
    }

    static uint32_t lastWsPush = 0;
    static uint32_t lastLcdMs  = 0;
    if (!gOtaInProgress && now - lastWsPush >= TELEMETRY_INTERVAL_MS) {
        lastWsPush = now;
        bool needWs  = (wsServer.connectedClients() > 0);
        bool needLcd = (gHasDisplay && (now - lastLcdMs >= 1000));
        if (needWs || needLcd) {
            TelemetryFrame snap;
            xSemaphoreTake(gStateMutex, portMAX_DELAY);
            snap = gLatest;
            xSemaphoreGive(gStateMutex);
            if (needWs) { String json = buildHudJson(snap); wsServer.broadcastTXT(json); }
            if (needLcd) { lastLcdMs = now; updateAtomLcd(snap); }
        }
    }
    if (!bridgeBusy) delay(2);
}
