#pragma once
#include <Arduino.h>

// ============================================================================
// 軽量 VESC UART プロトコルドライバ (FW 5.x / 6.x 互換)
// COMM_GET_VALUES (ID=4), COMM_SET_DUTY (ID=5), COMM_SET_CURRENT (ID=6)
// ============================================================================

struct VescData {
    float tempMosfet       = 0.0f; // [C]
    float tempMotor        = 0.0f; // [C]
    float avgMotorCurrent  = 0.0f; // [A]
    float avgInputCurrent  = 0.0f; // [A]
    float dutyCycleNow     = 0.0f; // [-1.0 .. 1.0]
    float rpm              = 0.0f; // [ERPM]
    float inpVoltage       = 0.0f; // [V]
    float ampHours         = 0.0f; // [Ah]
    float ampHoursCharged  = 0.0f; // [Ah]
    float wattHours        = 0.0f; // [Wh]
    float wattHoursCharged = 0.0f; // [Wh]
    int32_t tachometer     = 0;
    int32_t tachometerAbs  = 0;
    uint8_t faultCode      = 0;
    bool valid             = false;
    uint32_t lastUpdateMs  = 0;
};

struct VescLimits {
    float lCurrentMax   = 30.0f; // [A] offset 8..11 (float32)
    float lInCurrentMax = 15.0f; // [A] offset 16..19 (float32)
    float cutStartV     = 40.0f; // [V] offset 54..55 (float16 / 10)
    float cutEndV       = 36.0f; // [V] offset 56..57 (float16 / 10)
};

class VescUart {
public:
    void begin(HardwareSerial* serial) {
        _serial = serial;
    }

    bool getValues(VescData& out, uint32_t timeoutMs = 80) {
        if (!_serial) return false;
        while (_serial->available()) _serial->read(); // 古いバッファをクリア

        uint8_t payload[1] = { COMM_GET_VALUES };
        sendPacket(payload, 1);

        uint8_t rxBuf[128];
        int len = receivePacket(rxBuf, sizeof(rxBuf), timeoutMs);
        if (len < 55 || rxBuf[0] != COMM_GET_VALUES) {
            return false;
        }

        int idx = 1;
        out.tempMosfet       = readInt16(rxBuf, idx) / 10.0f;
        out.tempMotor        = readInt16(rxBuf, idx) / 10.0f;
        out.avgMotorCurrent  = readInt32(rxBuf, idx) / 100.0f;
        out.avgInputCurrent  = readInt32(rxBuf, idx) / 100.0f;
        idx += 4; // avg_id (skip)
        idx += 4; // avg_iq (skip)
        out.dutyCycleNow     = readInt16(rxBuf, idx) / 1000.0f;
        out.rpm              = static_cast<float>(readInt32(rxBuf, idx));
        out.inpVoltage       = readInt16(rxBuf, idx) / 10.0f;
        out.ampHours         = readInt32(rxBuf, idx) / 10000.0f;
        out.ampHoursCharged  = readInt32(rxBuf, idx) / 10000.0f;
        out.wattHours        = readInt32(rxBuf, idx) / 10000.0f;
        out.wattHoursCharged = readInt32(rxBuf, idx) / 10000.0f;
        out.tachometer       = readInt32(rxBuf, idx);
        out.tachometerAbs    = readInt32(rxBuf, idx);
        out.faultCode        = rxBuf[idx++];
        out.valid            = true;
        out.lastUpdateMs     = millis();
        return true;
    }

    // VESC直結スロットル(ADC1)のデコード開度 [0.0..1.0] と生電圧 [V] (および任意でADC2生電圧) を取得 (COMM_GET_DECODED_ADC = 32)
    bool getDecodedAdc(float& adc1Level, float& adc1Volt, uint32_t timeoutMs = 40, float* adc2VoltOut = nullptr) {
        if (!_serial) return false;
        while (_serial->available()) _serial->read();

        uint8_t payload[1] = { COMM_GET_DECODED_ADC };
        sendPacket(payload, 1);

        uint8_t rxBuf[32];
        int len = receivePacket(rxBuf, sizeof(rxBuf), timeoutMs);
        if (len < 17 || rxBuf[0] != COMM_GET_DECODED_ADC) {
            return false;
        }
        int idx = 1;
        adc1Level = static_cast<float>(readInt32(rxBuf, idx)) / 1000000.0f;
        adc1Volt  = static_cast<float>(readInt32(rxBuf, idx)) / 1000000.0f;
        (void)readInt32(rxBuf, idx); // adc2Level
        float adc2V = static_cast<float>(readInt32(rxBuf, idx)) / 1000000.0f;
        if (adc2VoltOut) *adc2VoltOut = adc2V;
        return true;
    }

    // モーター電流指令 [A] (通常前進用: 負値は0にクランプ)
    void setCurrent(float currentA) {
        if (!_serial) return;
        if (currentA < 0.0f) currentA = 0.0f;
        int32_t scaled = static_cast<int32_t>(currentA * 1000.0f);
        uint8_t payload[5];
        payload[0] = COMM_SET_CURRENT;
        payload[1] = (scaled >> 24) & 0xFF;
        payload[2] = (scaled >> 16) & 0xFF;
        payload[3] = (scaled >> 8) & 0xFF;
        payload[4] = scaled & 0xFF;
        sendPacket(payload, 5);
    }

    // 符号付きモーター電流指令 [A] (開発モードの停車時バック用: minReverseA..60A に制限)
    void setCurrentSigned(float currentA, float minReverseA = -10.0f) {
        if (!_serial) return;
        float lo = min(0.0f, minReverseA);
        currentA = constrain(currentA, lo, 60.0f);
        int32_t scaled = static_cast<int32_t>(currentA * 1000.0f);
        uint8_t payload[5];
        payload[0] = COMM_SET_CURRENT;
        payload[1] = (scaled >> 24) & 0xFF;
        payload[2] = (scaled >> 16) & 0xFF;
        payload[3] = (scaled >> 8) & 0xFF;
        payload[4] = scaled & 0xFF;
        sendPacket(payload, 5);
    }

    // デューティ比指令 [0.0 .. 0.95]
    void setDuty(float duty) {
        if (!_serial) return;
        if (duty < 0.0f) duty = 0.0f;
        if (duty > 0.95f) duty = 0.95f;
        int32_t scaled = static_cast<int32_t>(duty * 100000.0f);
        uint8_t payload[5];
        payload[0] = COMM_SET_DUTY;
        payload[1] = (scaled >> 24) & 0xFF;
        payload[2] = (scaled >> 16) & 0xFF;
        payload[3] = (scaled >> 8) & 0xFF;
        payload[4] = scaled & 0xFF;
        sendPacket(payload, 5);
    }

    // VESC MCCONF (FW 6.06: len=483, sig=788332866) の m_invert_direction (offset 416) を読み取る
    bool getMotorInvert(bool& invertedOut, uint32_t timeoutMs = 300) {
        if (!_serial) return false;
        uint8_t* rxBuf = static_cast<uint8_t*>(malloc(540));
        if (!rxBuf) return false;

        while (_serial->available()) _serial->read();
        uint8_t req[1] = { COMM_GET_MCCONF };
        sendPacket(req, 1);

        int len = receivePacket(rxBuf, 540, timeoutMs);
        bool ok = false;
        if (len == 484 && rxBuf[0] == COMM_GET_MCCONF) {
            int sigIdx = 1;
            uint32_t sig = static_cast<uint32_t>(readInt32(rxBuf, sigIdx));
            if (sig == MCCONF_SIGNATURE_606) {
                invertedOut = (rxBuf[1 + MCCONF_INVERT_OFFSET] != 0);
                ok = true;
            }
        }
        free(rxBuf);
        return ok;
    }

    // VESC MCCONF の m_invert_direction (offset 416) のみを安全に書き換えて EEPROM 保存する
    bool setMotorInvert(bool inverted, uint32_t timeoutMs = 450) {
        if (!_serial) return false;
        uint8_t* buf = static_cast<uint8_t*>(malloc(540));
        if (!buf) return false;

        setCurrent(0.0f);
        delay(10);
        while (_serial->available()) _serial->read();

        uint8_t req[1] = { COMM_GET_MCCONF };
        sendPacket(req, 1);
        int len = receivePacket(buf, 540, timeoutMs);
        if (len != 484 || buf[0] != COMM_GET_MCCONF) {
            free(buf);
            return false;
        }
        int sigIdx = 1;
        uint32_t sig = static_cast<uint32_t>(readInt32(buf, sigIdx));
        if (sig != MCCONF_SIGNATURE_606) {
            free(buf);
            return false;
        }

        uint8_t targetVal = inverted ? 1 : 0;
        if (buf[1 + MCCONF_INVERT_OFFSET] == targetVal) {
            free(buf);
            return true; // 既に一致しているためEEPROM再書込不要
        }

        buf[0] = COMM_SET_MCCONF;
        buf[1 + MCCONF_INVERT_OFFSET] = targetVal;
        while (_serial->available()) _serial->read();
        sendPacketLong(buf, 484);

        uint8_t ackBuf[16];
        int ackLen = receivePacket(ackBuf, sizeof(ackBuf), timeoutMs);
        free(buf);
        return (ackLen >= 1 && ackBuf[0] == COMM_SET_MCCONF);
    }

    // VESC ホールセンサー配列 (COMM_DETECT_HALL_FOC = 28) を自動計測し、MCCONF (offset 219..226) へ書き込んで EEPROM 保存する
    bool detectAndApplyHallFoc(float currentA, uint8_t outTable[8], uint8_t& errOut, uint32_t detectTimeoutMs = 22000) {
        errOut = 255;
        if (!_serial) return false;
        uint8_t* buf = static_cast<uint8_t*>(malloc(540));
        if (!buf) return false;

        setCurrent(0.0f);
        delay(20);
        while (_serial->available()) _serial->read();

        uint8_t reqMc[1] = { COMM_GET_MCCONF };
        sendPacket(reqMc, 1);
        int len = receivePacket(buf, 540, 450);
        if (len != 484 || buf[0] != COMM_GET_MCCONF) {
            free(buf);
            return false;
        }
        int sigIdx = 1;
        uint32_t sig = static_cast<uint32_t>(readInt32(buf, sigIdx));
        if (sig != MCCONF_SIGNATURE_606) {
            free(buf);
            return false;
        }

        int32_t scaledCurr = static_cast<int32_t>(constrain(currentA, 2.0f, 8.0f) * 1000.0f);
        uint8_t detReq[5] = {
            COMM_DETECT_HALL_FOC,
            static_cast<uint8_t>((scaledCurr >> 24) & 0xFF),
            static_cast<uint8_t>((scaledCurr >> 16) & 0xFF),
            static_cast<uint8_t>((scaledCurr >> 8) & 0xFF),
            static_cast<uint8_t>(scaledCurr & 0xFF)
        };
        while (_serial->available()) _serial->read();
        sendPacket(detReq, 5);

        uint8_t hrx[24];
        int hlen = receivePacket(hrx, sizeof(hrx), detectTimeoutMs);
        if (hlen < 10 || hrx[0] != COMM_DETECT_HALL_FOC) {
            free(buf);
            return false;
        }
        memcpy(outTable, &hrx[1], 8);
        errOut = hrx[9];
        if (errOut != 0 || outTable[0] != 255 || outTable[7] != 255) {
            free(buf);
            return false;
        }

        buf[0] = COMM_SET_MCCONF;
        memcpy(&buf[1 + MCCONF_HALL_TABLE_OFFSET], outTable, 8);
        delay(50);
        while (_serial->available()) _serial->read();
        sendPacketLong(buf, 484);

        uint8_t ackBuf[16];
        int ackLen = receivePacket(ackBuf, sizeof(ackBuf), 600);
        free(buf);
        return (ackLen >= 1 && ackBuf[0] == COMM_SET_MCCONF);
    }

    // VESC MCCONF の電流・電圧カットオフ設定を読み取る
    bool getLimits(VescLimits& out, uint32_t timeoutMs = 350) {
        if (!_serial) return false;
        uint8_t* rxBuf = static_cast<uint8_t*>(malloc(540));
        if (!rxBuf) return false;

        while (_serial->available()) _serial->read();
        uint8_t req[1] = { COMM_GET_MCCONF };
        sendPacket(req, 1);

        int len = receivePacket(rxBuf, 540, timeoutMs);
        bool ok = false;
        if (len == 484 && rxBuf[0] == COMM_GET_MCCONF) {
            int sigIdx = 1;
            uint32_t sig = static_cast<uint32_t>(readInt32(rxBuf, sigIdx));
            if (sig == MCCONF_SIGNATURE_606) {
                out.lCurrentMax   = readFloat32BE(rxBuf, 1 + 8);
                out.lInCurrentMax = readFloat32BE(rxBuf, 1 + 16);
                int cutIdx = 1 + 54;
                out.cutStartV     = readInt16(rxBuf, cutIdx) / 10.0f;
                out.cutEndV       = readInt16(rxBuf, cutIdx) / 10.0f;
                ok = true;
            }
        }
        free(rxBuf);
        return ok;
    }

    // VESC MCCONF の電流・電圧カットオフ設定のみを安全範囲で更新して EEPROM 保存する
    bool setLimits(const VescLimits& lim, uint32_t timeoutMs = 500) {
        if (!_serial) return false;
        uint8_t* buf = static_cast<uint8_t*>(malloc(540));
        if (!buf) return false;

        setCurrent(0.0f);
        delay(10);
        while (_serial->available()) _serial->read();

        uint8_t req[1] = { COMM_GET_MCCONF };
        sendPacket(req, 1);
        int len = receivePacket(buf, 540, timeoutMs);
        if (len != 484 || buf[0] != COMM_GET_MCCONF) {
            free(buf);
            return false;
        }
        int sigIdx = 1;
        uint32_t sig = static_cast<uint32_t>(readInt32(buf, sigIdx));
        if (sig != MCCONF_SIGNATURE_606) {
            free(buf);
            return false;
        }

        float motMax = constrain(lim.lCurrentMax, 5.0f, 55.0f);
        float batMax = constrain(lim.lInCurrentMax, 2.0f, 45.0f);
        float absMax = constrain(max(60.0f, motMax * 1.5f), 60.0f, 85.0f);
        float cEnd   = constrain(lim.cutEndV, 8.0f, 54.0f);
        float cStart = constrain(max(lim.cutStartV, cEnd + 0.5f), 8.5f, 56.0f);
        int16_t cStartRaw = static_cast<int16_t>(roundf(cStart * 10.0f));
        int16_t cEndRaw   = static_cast<int16_t>(roundf(cEnd * 10.0f));

        uint8_t origCopy[484];
        memcpy(origCopy, buf, 484);

        writeFloat32BE(buf, 1 + 8,  motMax);
        writeFloat32BE(buf, 1 + 12, -10.0f); // l_current_min = -10A (運搬時バック許可 / 電池回生は下の0Aで厳守)
        writeFloat32BE(buf, 1 + 16, batMax);
        writeFloat32BE(buf, 1 + 20, 0.0f);   // l_in_current_min = 0A (電池への回生充電禁止)
        writeFloat32BE(buf, 1 + 28, absMax); // l_abs_current_max
        writeInt16BE(buf, 1 + 50, 80);       // l_min_vin = 8.0V (DRV8302下限)
        writeInt16BE(buf, 1 + 54, cStartRaw);
        writeInt16BE(buf, 1 + 56, cEndRaw);

        if (memcmp(origCopy + 1, buf + 1, 483) == 0) {
            free(buf);
            return true; // 変更なしのためEEPROM書込スキップ
        }

        buf[0] = COMM_SET_MCCONF;
        while (_serial->available()) _serial->read();
        sendPacketLong(buf, 484);

        uint8_t ackBuf[16];
        int ackLen = receivePacket(ackBuf, sizeof(ackBuf), timeoutMs);
        free(buf);
        return (ackLen >= 1 && ackBuf[0] == COMM_SET_MCCONF);
    }

    // VESC APPCONF (FW 6.06: len=278, sig=2099347128) の app_adc_conf.voltage_max (offset 101, int16*1000) を読み取る
    bool getAdcVoltageMax(float& vMaxOut, uint32_t timeoutMs = 300) {
        if (!_serial) return false;
        uint8_t rxBuf[320];
        while (_serial->available()) _serial->read();
        uint8_t req[1] = { COMM_GET_APPCONF };
        sendPacket(req, 1);

        int len = receivePacket(rxBuf, sizeof(rxBuf), timeoutMs);
        if (len == (1 + APPCONF_LEN_606) && rxBuf[0] == COMM_GET_APPCONF) {
            int sigIdx = 1;
            uint32_t sig = static_cast<uint32_t>(readInt32(rxBuf, sigIdx));
            if (sig == APPCONF_SIGNATURE_606) {
                int vIdx = 1 + APPCONF_ADC_VMAX_OFFSET;
                vMaxOut = static_cast<float>(readInt16(rxBuf, vIdx)) / 1000.0f;
                return true;
            }
        }
        return false;
    }

    // VESC APPCONF の app_adc_conf.voltage_max (offset 101) のみを安全に書き換えて EEPROM 保存する
    bool setAdcVoltageMax(float vMax, uint32_t timeoutMs = 450) {
        if (!_serial) return false;
        uint8_t buf[320];
        while (_serial->available()) _serial->read();
        uint8_t req[1] = { COMM_GET_APPCONF };
        sendPacket(req, 1);

        int len = receivePacket(buf, sizeof(buf), timeoutMs);
        if (len != (1 + APPCONF_LEN_606) || buf[0] != COMM_GET_APPCONF) return false;

        int sigIdx = 1;
        uint32_t sig = static_cast<uint32_t>(readInt32(buf, sigIdx));
        if (sig != APPCONF_SIGNATURE_606) return false;

        float clamped = constrain(vMax, 1.50f, 3.50f);
        int16_t targetRaw = static_cast<int16_t>(lroundf(clamped * 1000.0f));
        int curIdx = 1 + APPCONF_ADC_VMAX_OFFSET;
        int16_t curRaw = readInt16(buf, curIdx);
        if (curRaw == targetRaw) return true; // 変更なしのためEEPROM書込スキップ

        writeInt16BE(buf, 1 + APPCONF_ADC_VMAX_OFFSET, targetRaw);
        buf[0] = COMM_SET_APPCONF;
        while (_serial->available()) _serial->read();
        sendPacketLong(buf, 1 + APPCONF_LEN_606);

        uint8_t ackBuf[16];
        int ackLen = receivePacket(ackBuf, sizeof(ackBuf), timeoutMs);
        return (ackLen >= 1 && ackBuf[0] == COMM_SET_APPCONF);
    }

private:
    static constexpr uint8_t  COMM_GET_VALUES          = 4;
    static constexpr uint8_t  COMM_SET_DUTY            = 5;
    static constexpr uint8_t  COMM_SET_CURRENT         = 6;
    static constexpr uint8_t  COMM_SET_MCCONF          = 13;
    static constexpr uint8_t  COMM_GET_MCCONF          = 14;
    static constexpr uint8_t  COMM_SET_APPCONF         = 16;
    static constexpr uint8_t  COMM_GET_APPCONF         = 17;
    static constexpr uint8_t  COMM_DETECT_HALL_FOC     = 28;
    static constexpr uint8_t  COMM_GET_DECODED_ADC     = 32;
    static constexpr uint32_t MCCONF_SIGNATURE_606     = 788332866UL;
    static constexpr size_t   MCCONF_HALL_TABLE_OFFSET = 219;
    static constexpr size_t   MCCONF_INVERT_OFFSET     = 416;
    static constexpr uint32_t APPCONF_SIGNATURE_606    = 2099347128UL;
    static constexpr size_t   APPCONF_LEN_606          = 278;
    static constexpr size_t   APPCONF_ADC_VMAX_OFFSET  = 101;

    HardwareSerial* _serial = nullptr;

    static uint16_t crc16(const uint8_t* data, size_t len) {
        uint16_t crc = 0;
        for (size_t i = 0; i < len; ++i) {
            crc ^= static_cast<uint16_t>(data[i]) << 8;
            for (int b = 0; b < 8; ++b) {
                if (crc & 0x8000) crc = (crc << 1) ^ 0x1021;
                else crc <<= 1;
            }
        }
        return crc;
    }

    void sendPacket(const uint8_t* payload, uint8_t len) {
        uint16_t crc = crc16(payload, len);
        uint8_t frame[16];
        int p = 0;
        frame[p++] = 2; // short packet start byte
        frame[p++] = len;
        memcpy(&frame[p], payload, len);
        p += len;
        frame[p++] = (crc >> 8) & 0xFF;
        frame[p++] = crc & 0xFF;
        frame[p++] = 3; // stop byte
        _serial->write(frame, p);
    }

    void sendPacketLong(const uint8_t* payload, uint16_t len) {
        uint16_t crc = crc16(payload, len);
        uint8_t hdr[3];
        hdr[0] = 3; // long packet start byte (>255B)
        hdr[1] = (len >> 8) & 0xFF;
        hdr[2] = len & 0xFF;
        uint8_t trl[3];
        trl[0] = (crc >> 8) & 0xFF;
        trl[1] = crc & 0xFF;
        trl[2] = 3;
        _serial->write(hdr, 3);
        _serial->write(payload, len);
        _serial->write(trl, 3);
    }

    int receivePacket(uint8_t* outBuf, size_t maxLen, uint32_t timeoutMs) {
        uint32_t start = millis();
        uint8_t startByte = 0;
        while (millis() - start < timeoutMs) {
            if (_serial->available()) {
                uint8_t b = _serial->read();
                if (b == 2 || b == 3) {
                    startByte = b;
                    break;
                }
            }
            delay(1);
        }
        if (startByte == 0) return -1;

        uint16_t payloadLen = 0;
        if (startByte == 2) {
            if (!readBytesTimeout(&startByte, 1, start, timeoutMs)) return -1;
            payloadLen = startByte;
        } else {
            uint8_t lenBytes[2];
            if (!readBytesTimeout(lenBytes, 2, start, timeoutMs)) return -1;
            payloadLen = (static_cast<uint16_t>(lenBytes[0]) << 8) | lenBytes[1];
        }
        if (payloadLen == 0 || payloadLen > maxLen) return -1;

        if (!readBytesTimeout(outBuf, payloadLen, start, timeoutMs)) return -1;
        uint8_t trailer[3];
        if (!readBytesTimeout(trailer, 3, start, timeoutMs)) return -1;
        if (trailer[2] != 3) return -1;

        uint16_t rxCrc = (static_cast<uint16_t>(trailer[0]) << 8) | trailer[1];
        if (rxCrc != crc16(outBuf, payloadLen)) return -1;
        return static_cast<int>(payloadLen);
    }

    bool readBytesTimeout(uint8_t* dst, size_t count, uint32_t startMs, uint32_t timeoutMs) {
        size_t got = 0;
        while (got < count) {
            if (_serial->available()) {
                dst[got++] = _serial->read();
            } else {
                if (millis() - startMs >= timeoutMs) return false;
                delay(1);
            }
        }
        return true;
    }

    static int16_t readInt16(const uint8_t* buf, int& idx) {
        int16_t v = (static_cast<int16_t>(buf[idx]) << 8) | buf[idx + 1];
        idx += 2;
        return v;
    }

    static int32_t readInt32(const uint8_t* buf, int& idx) {
        int32_t v = (static_cast<int32_t>(buf[idx]) << 24) |
                    (static_cast<int32_t>(buf[idx + 1]) << 16) |
                    (static_cast<int32_t>(buf[idx + 2]) << 8) |
                    buf[idx + 3];
        idx += 4;
        return v;
    }

    static float readFloat32BE(const uint8_t* buf, size_t off) {
        uint32_t u = (static_cast<uint32_t>(buf[off]) << 24) |
                     (static_cast<uint32_t>(buf[off + 1]) << 16) |
                     (static_cast<uint32_t>(buf[off + 2]) << 8) |
                     static_cast<uint32_t>(buf[off + 3]);
        float f = 0.0f;
        memcpy(&f, &u, sizeof(f));
        return f;
    }

    static void writeFloat32BE(uint8_t* buf, size_t off, float val) {
        if (fabsf(val) < 1.5e-38f) val = 0.0f;
        uint32_t u = 0;
        memcpy(&u, &val, sizeof(u));
        buf[off]     = static_cast<uint8_t>((u >> 24) & 0xFF);
        buf[off + 1] = static_cast<uint8_t>((u >> 16) & 0xFF);
        buf[off + 2] = static_cast<uint8_t>((u >> 8) & 0xFF);
        buf[off + 3] = static_cast<uint8_t>(u & 0xFF);
    }

    static void writeInt16BE(uint8_t* buf, size_t off, int16_t val) {
        uint16_t u = static_cast<uint16_t>(val);
        buf[off]     = static_cast<uint8_t>((u >> 8) & 0xFF);
        buf[off + 1] = static_cast<uint8_t>(u & 0xFF);
    }
};
