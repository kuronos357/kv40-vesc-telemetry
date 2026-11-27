#pragma once

// このファイルを secrets.h にコピーして、ご自身の Wi-Fi と Cloudflare Workers 設定を記入してください。
// secrets.h は .gitignore により Git 管理から除外されます。

static const char* WIFI_SSID     = "YOUR_WIFI_SSID";
static const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

static constexpr WifiCred KNOWN_WIFIS[] = {
    { "YOUR_WIFI_SSID",    "YOUR_WIFI_PASSWORD" },
    { "YOUR_HOTSPOT_SSID", "YOUR_HOTSPOT_PASSWORD" },
};
static constexpr size_t KNOWN_WIFI_COUNT = sizeof(KNOWN_WIFIS) / sizeof(KNOWN_WIFIS[0]);

// テザリングに繋がらない場合のフォールバック SoftAP（車載 HUD・リアカメラ単体確認用）
static const char* FALLBACK_AP_SSID = "KV40-HUD";
static const char* FALLBACK_AP_PASS = "change-me-1234";

// Cloudflare Workers テレメトリ送信先（Worker 側の INGEST_KEY と一致させる）
static const char* TELEMETRY_URL  = "https://your-telemetry-worker.workers.dev/api/ingest";
static const char* TELEMETRY_KEY  = "change-me-ingest-key";
