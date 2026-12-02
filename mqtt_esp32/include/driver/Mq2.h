#pragma once
// ============================================================
// 【文件归属】负责人：袁霖
// MQ-2 可燃气体传感器（模拟量通道）
//
// 定位要说清楚：MQ-2 输出的不是浓度，而是敏感体电阻 Rs。
// 浓度是"算"出来的：Rs → Rs/R0 → 标定曲线 → ppm。
// 因此这里给出的是"相对浓度估算值"，不是计量结果：
//   · 同批传感器一致性差（±30~50%），每颗都要单独标定 R0；
//   · 老化、温湿度都会让基线漂移；
//   · 分不清气体种类（烟雾/LPG/氢/酒精都让它升）。
// 工程上正确的用法是"超限报警 + 趋势"，不是报绝对浓度。
//
// 硬件连接（FC-22 模块）：
//   VCC → 5V（加热丝约 150mA，3.3V 带不动，读数会失真）
//   GND → GND
//   AO  → 10k/20k 分压 → GPIO1（ADC1_CH0）
//   DO  → 不用（LM393 比较器输出，5V 电平，接之前要处理）
// ============================================================

#include <cstdint>

class Mq2 {
public:
    static constexpr int   kAdcPin  = 1;        // ADC1 = GPIO1~10；8/9 已给 I2C
    static constexpr float kSupplyV = 5.0f;     // 模块供电电压
    static constexpr float kDivider = 3.0f;     // (10k+20k)/20k，分压比
    static constexpr float kRlOhm   = 10000.f;  // 模块负载电阻 RL，需按实物实测
    static constexpr float kAirRatio = 9.8f;    // 洁净空气中 Rs/R0 的典型值

    // 标定曲线：log10(Rs/R0) = m * log10(ppm) + b
    // 默认值按 MQ-2 手册 LPG 曲线取两点（1000ppm≈0.8、5000ppm≈0.35）拟合，
    // 仅用于"能出个数量级"，正式使用要自己标定后改这两个常数。
    static constexpr float kCurveM = -0.5136f;
    static constexpr float kCurveB =  1.4439f;

    bool begin();          // 配置 ADC + 从 NVS 恢复标定参数
    bool sample();         // 读一次（内部多次取样平均），刷新全部派生量

    // 洁净空气标定：取当前 Rs 算 R0 并写 NVS。
    // 必须在通风良好的环境、预热 1~3 分钟后调用。
    bool calibrateR0();

    // 派生量
    float milliVolts() const { return _voMilli; }   // 分压还原后的 AO 电压(mV)
    float rsOhm()      const { return _rs; }
    float ratio()      const { return _ratio; }     // Rs/R0
    float ppm()        const { return _ppm; }       // 估算浓度
    float r0()         const { return _r0; }
    bool  calibrated() const { return _hasR0; }
    bool  valid()      const { return _valid; }     // 最近一次采样是否有效

private:
    bool  loadCalib();
    bool  saveCalib();

    float _voMilli = 0.f;   // 分压还原后的电压（mV）
    float _rs      = 0.f;
    float _ratio   = 0.f;
    float _ppm     = 0.f;
    float _r0      = 0.f;
    float _m       = kCurveM;
    float _b       = kCurveB;
    bool  _hasR0   = false;
    bool  _valid   = false;
};
