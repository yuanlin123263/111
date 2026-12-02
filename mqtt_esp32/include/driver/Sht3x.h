#pragma once
// ============================================================
// 【文件归属】负责人：袁霖
// SHT3x 温湿度传感器驱动（I2C）
//
// 为什么不做单例，而是由 DeviceController 持有：
//   1. 传感器只有 DeviceController 一个使用者，生命周期跟着它走最直观；
//      做成单例会让"谁初始化了 I2C 总线"变得含糊——两个地方都能 begin()，
//      总线上到底被谁改过就说不清了。
//   2. 单例是"全局可变状态"，将来要换型号 / 挂第二颗传感器（比如柜内柜外
//      各一颗）时，得先拆单例。成员变量天然支持多个实例。
//   3. 与 StatusLed 的差别在这里：LED 是"全板唯一且随时可能被任何模块点亮"
//      的公共设施，传感器是纯粹的受控外设，归属明确。
//
// 职责边界：只负责 I2C 上的读写与"读到/没读到"的判定，不做滤波、不做报警
// 判断（那些属于业务层），也不管遥测组包。
//
// 依赖：Adafruit SHT31 Library（同一实现兼容 SHT30/31/35），
//       已在 platformio.ini 的 lib_deps 声明。
// ============================================================

#include <cstdint>
#include <Adafruit_SHT31.h>

class Sht3x {
public:
    Sht3x() = default;
    

    // 初始化 I2C 与被测设备。
    //   sda/scl：默认 GPIO8 / GPIO9（避开 4 继电器、5 Modbus-DE、
    //            16/17 UART2、48 WS2812；33~37 被 Octal PSRAM 占用）
    //   addr   ：ADDR 接 GND = 0x44，接 3V3 = 0x45
    // 返回 false 表示总线上没应答（接线反了 / 模块没供电 / 地址不对）。
    // 失败时打印具体排查步骤，现场看串口就能定位。
    bool begin(int sdaPin = 8, int sclPin = 9, uint8_t addr = 0x44);

    // 读一次，成功返回 true 并刷新 lastTemp/lastHumi。
    // 注意：内部阻塞约 15ms 等转换完成，只能在采样任务里调，
    // 不能在 deviceTask 里调（那里要保证 mb.task() ≤1ms）。
    bool read(float& tempC, float& humiPct);

    // 最近一次成功读数。
    // 读失败时上层用它兜底，但必须配 failCount 一起判断：
    // 长时间连续失败说明传感器真挂了，继续用旧值就是"假正常"。
    float lastTemp() const { return _lastTemp; }
    float lastHumi() const { return _lastHumi; }

    bool     ready()     const { return _ready; }
    bool     hasValue()  const { return _hasValue; }
    uint32_t failCount() const { return _failCount; }
    uint8_t  address()   const { return _addr; }

private:
    Adafruit_SHT31 _sht;

    bool     _ready    = false;
    bool     _hasValue = false;
    uint8_t  _addr     = 0x44;
    float    _lastTemp = 0.f;
    float    _lastHumi = 0.f;
    uint32_t _failCount = 0;
};
