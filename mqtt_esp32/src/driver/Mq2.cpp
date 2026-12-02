#include "driver/Mq2.h"

#include <Arduino.h>
#include <Preferences.h>
#include <cmath>

namespace {

constexpr const char *kNs = "mq2";        // NVS 命名空间

// 采样次数：ADC 噪声不小，取 8 次平均比单次稳，耗时可忽略（每次几十 µs）
constexpr int kSamples = 8;

} // namespace

bool Mq2::begin()
{
    analogReadResolution(12);                       // 0~4095
    analogSetPinAttenuation(kAdcPin, ADC_11db);     // 量程约 0~3.1V，覆盖分压后的 3.3V

    loadCalib();

    Serial.printf("[MQ2] 就绪：AO=GPIO%d，RL=%.0fΩ，R0=%s\n",
                  kAdcPin, kRlOhm,
                  _hasR0 ? String(_r0, 0).c_str() : "未标定（先跑 calibrateR0）");
    return true;
}

bool Mq2::sample()
{
    // 多次取样求平均：MQ-2 的 AO 上叠加着加热丝的开关噪声
    uint32_t sum = 0;
    for (int i = 0; i < kSamples; ++i)
        sum += analogReadMilliVolts(kAdcPin);

    const float adcMv = float(sum) / kSamples;

    // 还原分压前的 AO 电压：ADC 看到的是 Vo × 20k/(10k+20k)
    _voMilli = adcMv * kDivider;

    const float vo = _voMilli / 1000.0f;
    _valid = (vo > 0.01f) && (vo < kSupplyV);

    if (!_valid) {
        // 0V 或接近供电电压：多半是没供电 / 分压接错 / 传感器没插
        return false;
    }

    // Rs 与 RL 串联分压：Vo = Vc × RL/(Rs+RL)  →  Rs = (Vc-Vo)/Vo × RL
    _rs = (kSupplyV - vo) / vo * kRlOhm;

    if (!_hasR0)
        return true;                  // 还没标定，只能给出 Rs

    _ratio = _rs / _r0;

    // 曲线反解：ppm = 10^((log10(Rs/R0) - b) / m)
    if (_ratio > 0.f) {
        const float lg = (log10f(_ratio) - _b) / _m;
        _ppm = powf(10.0f, lg);
    } else {
        _ppm = 0.f;
    }
    return true;
}

bool Mq2::calibrateR0()
{
    // 取若干次 Rs 的中位数更抗偶发干扰，这里用平均 + 丢弃异常值简化实现
    float sum = 0.f;
    int   n   = 0;
    for (int i = 0; i < 20; ++i) {
        if (sample()) {
            sum += _rs;
            ++n;
        }
        delay(20);
    }
    if (n < 10) {
        Serial.println("[MQ2] 标定失败：采样不稳定或有无效值");
        return false;
    }

    // 洁净空气中 Rs/R0 ≈ 9.8，所以 R0 = Rs / 9.8
    _r0    = (sum / n) / kAirRatio;
    _hasR0 = true;
    Serial.printf("[MQ2] 标定完成：Rs(空气)=%.0fΩ，R0=%.0fΩ\n", sum / n, _r0);

    return saveCalib();
}

bool Mq2::loadCalib()
{
    Preferences p;
    if (!p.begin(kNs, /*readOnly=*/true))
        return false;

    const float r0 = p.getFloat("r0", 0.f);
    _m = p.getFloat("m", kCurveM);
    _b = p.getFloat("b", kCurveB);
    p.end();

    if (r0 > 0.f) {
        _r0    = r0;
        _hasR0 = true;
    }
    return _hasR0;
}

bool Mq2::saveCalib()
{
    Preferences p;
    if (!p.begin(kNs, /*readOnly=*/false)) {
        Serial.println("[MQ2] NVS 打开失败，标定值不会持久化");
        return false;
    }
    p.putFloat("r0", _r0);
    p.putFloat("m", _m);
    p.putFloat("b", _b);
    p.end();
    return true;
}
