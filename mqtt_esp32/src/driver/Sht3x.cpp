#include "driver/Sht3x.h"

#include <Arduino.h>
#include <Wire.h>
#include <cmath>

bool Sht3x::begin(int sdaPin, int sclPin, uint8_t addr)
{
    // 先把总线建起来：100kHz 是 I2C 标准模式，面包板 + 20cm 杜邦线也稳。
    // 想更快可以上 400kHz，但线一长就容易 NAK，先用低速把链路跑通。
    Wire.begin(sdaPin, sclPin, 100000);

    // 超时保护：传感器接触不良时，默认实现可能一直等 ACK，
    // 把整个采样任务卡死；设了超时最差只是这一次读失败。
    Wire.setTimeOut(50);

    _addr = addr;
    if (!_sht.begin(addr)) {
        _ready = false;
        Serial.printf("[SHT3x] 未找到设备 addr=0x%02X，请检查：\n"
                      "        1) 模块 VIN 是否接了 3V3（不是板子的 VIN/5V）\n"
                      "        2) SDA=GPIO%d / SCL=GPIO%d 是否接反\n"
                      "        3) ADDR 是否接 GND（接 3V3 则是 0x45）\n",
                      addr, sdaPin, sclPin);

        // 顺手扫一遍总线。这一步比让人拿万用表量快得多：
        //   - 扫到 0x45 而不是 0x44 → ADDR 接错了，不是坏
        //   - 扫到 0x44 但 begin 失败 → 地址对，读时序/上拉有问题
        //   - 一个都没有 → 供电或 SDA/SCL 没接上
        Serial.println("[SHT3x] 扫描 I2C 总线：");
        int found = 0;
        for (uint8_t a = 1; a < 127; ++a) {
            Wire.beginTransmission(a);
            if (Wire.endTransmission() == 0) {
                Serial.printf("        0x%02X 有应答\n", a);
                ++found;
            }
        }
        if (found == 0)
            Serial.println("        无任何设备应答 —— 先查供电与两根信号线");
        return false;
    }

    _ready = true;
    Serial.printf("[SHT3x] 就绪：addr=0x%02X, SDA=GPIO%d, SCL=GPIO%d\n",
                  addr, sdaPin, sclPin);
    return true;
}

bool Sht3x::read(float& tempC, float& humiPct)
{
    if (!_ready)
        return false;

    // 库内部发单次测量命令并等待转换（high repeatability 约 15ms）。
    // 失败时返回 NAN 而不是 0 —— 必须用 isnan 判，不能拿 0 当默认值，
    // 否则 0°C / 0%RH 这种"看起来正常"的假数据会直接进曲线。
    const float t = _sht.readTemperature();
    const float h = _sht.readHumidity();

    if (std::isnan(t) || std::isnan(h)) {
        ++_failCount;
        return false;
    }

    _lastTemp = t;
    _lastHumi = h;
    _hasValue = true;

    tempC   = t;
    humiPct = h;
    return true;
}
