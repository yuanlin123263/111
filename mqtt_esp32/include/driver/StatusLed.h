#pragma once
// ============================================================
// 【文件归属】负责人：袁霖
// 板载 WS2812 状态灯
//
// 从原来的全局单例改成普通类，由 DeviceController 持有：
//   LED 只有设备层在用（继电器状态回显），归属明确；
//   单例会让"谁点亮了灯"变得不可追踪，调试时反而更难。
//
// 硬件说明：板载标 RGB 的 5050 封装是 WS2812（内置驱动 IC），
// 单总线时序协议，不能用 digitalWrite / ledc 驱动。
// 官方 DevKitC-1 接 GPIO48；克隆板常见 48 / 38 / 47。
// ============================================================

#include <cstdint>
#include <Adafruit_NeoPixel.h>

class StatusLed {
public:
    // 数据引脚：换板子只改这一行
    static constexpr int kPin = 48;

    // 直视很刺眼，限幅到 1/8 左右；顺带把电流从 60mA 压到几 mA
    static constexpr uint8_t kBrightness = 32;

    StatusLed() = default;
    StatusLed(const StatusLed&) = delete;
    StatusLed& operator=(const StatusLed&) = delete;

    void begin();
    void setColor(uint8_t r, uint8_t g, uint8_t b);
    void off();
    bool ready() const { return _ready; }

    // 探测板载 RGB 到底接在哪个脚：依次在 48/38/47 上点亮红/绿/蓝，
    // 看实际亮什么颜色就知道该填哪个（亮红=48，亮绿=38，亮蓝=47）。
    // 静态函数：只做一次性探测，不需要对象状态。
    static void probeCandidates();

private:
    // 引脚是编译期常量，所以可以直接作为成员初始化；
    // 单像素、NEO_GRB + 800kHz，与常见 WS2812 模块一致。
    Adafruit_NeoPixel _strip{1, kPin, NEO_GRB + NEO_KHZ800};
    bool _ready = false;
};
