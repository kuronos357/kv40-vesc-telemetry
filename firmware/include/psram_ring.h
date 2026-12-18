#pragma once
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// ============================================================================
// PSRAM 退避リングバッファ (Cloudflare /api/ingest v2 送信項目 23列のみ格納)
// ============================================================================

struct CloudRow {
    uint32_t tsMs         = 0;
    float    vBat         = 0.0f;
    float    iBat         = 0.0f;
    float    vMot         = 0.0f;
    float    iMot         = 0.0f;
    float    duty         = 0.0f;
    float    powerW       = 0.0f;
    float    wh           = 0.0f;
    float    ah           = 0.0f;
    float    socPct       = 100.0f;
    float    speedKmh     = 0.0f;
    float    distKm       = 0.0f;
    float    tempFet      = 0.0f;
    uint8_t  fault        = 0;
    double   lat          = 0.0;
    double   lon          = 0.0;
    float    gpsSpeedKmh  = 0.0f;
    uint32_t sats         = 0;
    float    ax           = 0.0f;
    float    ay           = 0.0f;
    float    az           = 0.0f;
    float    throttleNorm = 0.0f;
    uint8_t  driveMode    = 0;
};

class PsramRingBuffer {
public:
    static constexpr size_t PSRAM_CAP    = 18000; // 5Hz x 60分
    static constexpr size_t FALLBACK_CAP = 120;

    void init() {
        _mutex = xSemaphoreCreateMutex();
        if (psramFound()) {
            _buf = static_cast<CloudRow*>(ps_malloc(sizeof(CloudRow) * PSRAM_CAP));
            if (_buf) {
                _cap = PSRAM_CAP;
                Serial.printf("[RING] Allocated %u rows in PSRAM (%.2f MB)\n",
                              static_cast<unsigned>(_cap),
                              (sizeof(CloudRow) * _cap) / (1024.0f * 1024.0f));
                return;
            }
        }
        _buf = static_cast<CloudRow*>(malloc(sizeof(CloudRow) * FALLBACK_CAP));
        _cap = _buf ? FALLBACK_CAP : 0;
        Serial.printf("[RING] Fallback RAM buffer: %u rows\n", static_cast<unsigned>(_cap));
    }

    void push(const CloudRow& row) {
        if (!_buf || _cap == 0 || !_mutex) return;
        xSemaphoreTake(_mutex, portMAX_DELAY);
        _buf[_head] = row;
        _head = (_head + 1) % _cap;
        if (_count == _cap) {
            _tail = (_tail + 1) % _cap;
        } else {
            _count++;
        }
        xSemaphoreGive(_mutex);
    }

    size_t count() const {
        if (!_mutex) return 0;
        xSemaphoreTake(_mutex, portMAX_DELAY);
        size_t c = _count;
        xSemaphoreGive(_mutex);
        return c;
    }

    size_t peek(CloudRow* dst, size_t maxCount) const {
        if (!_buf || !_mutex) return 0;
        xSemaphoreTake(_mutex, portMAX_DELAY);
        size_t n = min(maxCount, _count);
        for (size_t i = 0; i < n; ++i) {
            dst[i] = _buf[(_tail + i) % _cap];
        }
        xSemaphoreGive(_mutex);
        return n;
    }

    void consume(size_t n) {
        if (!_mutex) return;
        xSemaphoreTake(_mutex, portMAX_DELAY);
        size_t c = min(n, _count);
        _tail = (_tail + c) % _cap;
        _count -= c;
        xSemaphoreGive(_mutex);
    }

    void clear() {
        if (!_mutex) return;
        xSemaphoreTake(_mutex, portMAX_DELAY);
        _head = _tail = _count = 0;
        xSemaphoreGive(_mutex);
    }

private:
    CloudRow*         _buf   = nullptr;
    size_t            _cap   = 0;
    size_t            _head  = 0;
    size_t            _tail  = 0;
    size_t            _count = 0;
    SemaphoreHandle_t _mutex = nullptr;
};
