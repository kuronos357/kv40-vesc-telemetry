#pragma once
#include <Arduino.h>
#include "config.h"
#include "config_store.h"
#include "psram_ring.h"

// ============================================================================
// 制御ポリシー・G8スロットル3段フィルタ・システム効率・CP30-BAブレーカモデル
// ============================================================================

struct TelemetryFrame {
    uint32_t tsMs           = 0;
    bool     vescOk         = false;
    float    vBat           = 0.0f;
    float    iBat           = 0.0f;
    float    vMot           = 0.0f;
    float    iMot           = 0.0f;
    float    duty           = 0.0f;
    float    powerW         = 0.0f;
    float    pMechW         = 0.0f;
    float    emEffPct       = -1.0f; // ESC+モーター効率 [%] (低負荷時は -1)
    float    sysEffPct      = -1.0f; // 電池発熱込みシステム効率 [%] (低負荷時は -1)
    float    brkPct         = 0.0f;  // ブレーカ遮断閾値に対する負荷率 [0..150%]
    float    brkTheta       = 0.0f;  // 超過エネルギー積算値 [A^2*s]
    uint8_t  brkMode        = DEFAULT_BRK_MODE;
    bool     brkGuardActive = false;
    float    dPowerDt       = 0.0f;
    float    dIBatDt        = 0.0f;
    float    wh             = 0.0f;
    float    ah             = 0.0f;
    float    socPct         = 100.0f;
    float    speedKmh       = 0.0f;
    float    distKm         = 0.0f;
    float    tempFet        = 0.0f;
    uint8_t  fault          = 0;
    bool     gpsFix         = false;
    double   lat            = 0.0;
    double   lon            = 0.0;
    float    gpsSpeedKmh    = 0.0f;
    uint32_t sats           = 0;
    float    ax             = 0.0f;
    float    ay             = 0.0f;
    float    az             = 0.0f;
    float    throttleNorm   = 0.0f;
    float    mcuAdcVolt     = 0.0f;  // AtomS3R G8 実測電位 [V]
    float    cmdCurrentA    = 0.0f;
    uint8_t  driveMode      = 0;
    bool     softCut        = false;
};

static inline CloudRow toCloudRow(const TelemetryFrame& f) {
    CloudRow r;
    r.tsMs         = f.tsMs;
    r.vBat         = f.vBat;
    r.iBat         = f.iBat;
    r.vMot         = f.vMot;
    r.iMot         = f.iMot;
    r.duty         = f.duty;
    r.powerW       = f.powerW;
    r.wh           = f.wh;
    r.ah           = f.ah;
    r.socPct       = f.socPct;
    r.speedKmh     = f.speedKmh;
    r.distKm       = f.distKm;
    r.tempFet      = f.tempFet;
    r.fault        = f.fault;
    r.lat          = f.lat;
    r.lon          = f.lon;
    r.gpsSpeedKmh  = f.gpsSpeedKmh;
    r.sats         = f.sats;
    r.ax           = f.ax;
    r.ay           = f.ay;
    r.az           = f.az;
    r.throttleNorm = f.throttleNorm;
    r.driveMode    = f.driveMode;
    return r;
}

static inline float wheelOmegaRadS(float speedKmh, float wheelM) {
    return (2.0f * 3.14159265f) * (speedKmh / 3.6f) / max(0.2f, wheelM);
}

// G8 スロットル 3段ノイズ・スパイク除去 + 非対称スルーレートフィルタ
class ThrottleFilter {
public:
    struct Sample {
        uint16_t rawAdc  = 0;
        float    volt    = 0.0f;
        float    norm    = 0.0f;
        bool     overVol = false;
    };

    Sample read(int pin, const RuntimeConfig& cfg, uint32_t nowMs) {
        int burstRaw[5], burstMv[5];
        for (int i = 0; i < 5; ++i) {
            burstRaw[i] = analogRead(pin);
            burstMv[i]  = analogReadMilliVolts(pin);
        }
        int medRaw = median5(burstRaw);
        int medMv  = median5(burstMv);

        if (!_init) {
            for (int i = 0; i < 5; ++i) { _histRaw[i] = medRaw; _histMv[i] = medMv; }
            _init = true;
        } else {
            _histRaw[_idx] = medRaw;
            _histMv[_idx]  = medMv;
            _idx = (_idx + 1) % 5;
        }

        int rawAdc = median5(_histRaw);
        float volt = static_cast<float>(median5(_histMv)) / 1000.0f;

        float rawNorm = 0.0f;
        int32_t span = static_cast<int32_t>(cfg.thrMax) - static_cast<int32_t>(cfg.thrMin);
        if (abs(span) >= 50) {
            rawNorm = constrain(static_cast<float>(rawAdc - static_cast<int32_t>(cfg.thrMin)) /
                                static_cast<float>(span), 0.0f, 1.0f);
        }

        bool overVol = (volt >= cfg.thrCutV);
        if (overVol) {
            _slew = 0.0f;
        } else {
            float dtS = (_lastMs == 0) ? 0.02f : constrain((nowMs - _lastMs) / 1000.0f, 0.005f, 0.25f);
            _slew = (rawNorm > _slew) ? min(rawNorm, _slew + THROTTLE_RISE_RATE_PER_S * dtS) : rawNorm;
        }
        _lastMs = nowMs;

        Sample out;
        out.rawAdc  = static_cast<uint16_t>(constrain(rawAdc, 0, 4095));
        out.volt    = volt;
        out.norm    = _slew;
        out.overVol = overVol;
        return out;
    }

private:
    int      _histRaw[5] = { 0, 0, 0, 0, 0 };
    int      _histMv[5]  = { 0, 0, 0, 0, 0 };
    uint8_t  _idx        = 0;
    bool     _init       = false;
    float    _slew       = 0.0f;
    uint32_t _lastMs     = 0;

    static int median5(const int a[5]) {
        int b[5] = { a[0], a[1], a[2], a[3], a[4] };
        for (int i = 1; i < 5; ++i) {
            int k = b[i], j = i - 1;
            while (j >= 0 && b[j] > k) { b[j + 1] = b[j]; --j; }
            b[j + 1] = k;
        }
        return b[2];
    }
};

// システム効率 η_sys (電池内部発熱込み) および ESC+モーター効率の算出
static inline void computeSystemEfficiency(TelemetryFrame& f, const RuntimeConfig& cfg) {
    const float omega = wheelOmegaRadS(f.speedKmh, cfg.wheelM);
    const float vRef  = omega * (MOTOR_IRON_REF_WHEEL_M / (2.0f * 3.14159265f));
    const float pEm   = MOTOR_KT_NM_PER_A * fabsf(f.iMot) * omega;
    const float pIron = MOTOR_IRON_C1 * vRef + MOTOR_IRON_C2 * vRef * vRef;
    f.pMechW = max(0.0f, pEm - pIron);
    if (f.iBat >= 1.5f && fabsf(f.iMot) > 0.2f && f.vBat >= 5.0f && vRef >= 0.3f) {
        const float pEsc  = f.vBat * f.iBat;
        const float pChem = (f.vBat + f.iBat * cfg.rpackOhm) * f.iBat;
        f.emEffPct  = (pEsc > 1.0f)  ? constrain(100.0f * f.pMechW / pEsc, 0.0f, 99.9f) : -1.0f;
        f.sysEffPct = (pChem > 1.0f) ? constrain(100.0f * f.pMechW / pChem, 0.0f, 99.9f) : -1.0f;
    } else {
        f.emEffPct  = -1.0f;
        f.sysEffPct = -1.0f;
    }
}

// 三菱 CP30-BA 5A (CURVE M 流体電磁式) 超過バケツ保護アシスト
struct BreakerAssistState {
    float theta       = 0.0f;
    bool  guardActive = false;

    void reset() {
        theta       = 0.0f;
        guardActive = false;
    }

    // 状態遷移したとき 1(ON遷移) / -1(OFF遷移) / 0(変化なし) を返す
    int step(float iBat, float dtSec, const RuntimeConfig& cfg, float& pctOut, float& blockThOut) {
        const float dtB    = constrain(dtSec, 0.02f, 2.0f);
        const float ibPos  = max(0.0f, iBat);
        const float iHold  = cfg.brkHoldA;
        const float tauC   = cfg.brkTauS;
        const float tripTh = cfg.brkTrip;
        const float safety = cfg.brkSafety;

        if (ibPos > iHold) {
            theta += (ibPos * ibPos - iHold * iHold) * dtB;
        } else {
            float ratio    = ibPos / iHold;
            float coolFrac = max(0.0f, 1.0f - ratio * ratio);
            theta *= expf(-dtB * coolFrac / tauC);
        }
        theta = constrain(theta, 0.0f, tripTh * 1.5f);

        blockThOut = tripTh * safety;
        const float releaseTh = blockThOut * 0.90f;
        int edge = 0;
        if (cfg.brkMode != 0) {
            if (!guardActive && theta >= blockThOut) {
                guardActive = true;
                edge = 1;
            } else if (guardActive && theta <= releaseTh) {
                guardActive = false;
                edge = -1;
            }
        } else {
            guardActive = false;
        }
        pctOut = constrain(100.0f * theta / tripTh, 0.0f, 150.0f);
        return edge;
    }
};

// 前進・運搬バック共通の電流指令算出ポリシー
static inline float computeThrottleCommand(float throttleNorm, uint8_t driveMode, bool softCut,
                                           bool allowReverse, bool brkGuardActive,
                                           const TelemetryFrame& state, const RuntimeConfig& cfg) {
    if (softCut) return 0.0f;
    const float db = cfg.thrDeadband;

    // 運搬用バック (ソフトスロットル負側のみ・前進回転中はブロック)
    if (allowReverse && throttleNorm < -0.01f) {
        if (state.vescOk && state.duty > 0.02f) return 0.0f;
        float mag = fabsf(throttleNorm);
        if (mag <= db) return 0.0f;
        float scaled  = (mag - db) / max(0.05f, 1.0f - db);
        float revMax  = min(REVERSE_MAX_CURRENT_A, cfg.modeMaxA[driveMode % 3]);
        float targetA = scaled * revMax;
        if (state.vescOk && state.vBat > 5.0f && state.vBat < cfg.lowVoltWarn) {
            targetA = min(targetA, 5.0f);
        }
        return -max(0.0f, targetA);
    }

    if (throttleNorm <= db) return 0.0f;
    float scaled  = (throttleNorm - db) / max(0.05f, 1.0f - db);
    float targetA = scaled * cfg.modeMaxA[driveMode % 3];

    if (state.vescOk && state.vBat > 5.0f && state.vBat < cfg.lowVoltWarn) {
        targetA = min(targetA, 5.0f);
    }

    if (cfg.brkMode != 0 && brkGuardActive && state.vescOk && state.vBat > 5.0f) {
        const float ibCap  = cfg.brkHoldA * 0.90f; // 4.5A相当: 走り続けながら鉄芯が戻る最小介入
        const float omega  = wheelOmegaRadS(state.speedKmh, cfg.wheelM);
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
