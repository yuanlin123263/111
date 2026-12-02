#pragma once
// ============================================================
// 【文件归属】负责人：袁霖
// 设备业务层：独立任务，从 rxQueue 取消息 → 解析 → 驱动 GPIO
//
// 为什么独立成类，而不塞进 main.cpp 的 loop()：
//   1. loop() 里同时做"解析"和"驱动"，业务逻辑与调度混在一起；
//      加第二个指令就会失控（典型的回调地狱起点）。
//   2. 独立任务有固定栈，能用 uxTaskGetStackHighWaterMark 实测余量；
//      塞在 loop() 里则和 Arduino 框架共用 loopTask 的栈，测不准。
//   3. mqttTask 保持"只搬字节、不解析"的纯粹性：
//      网络层不该知道 JSON 长什么样。
//
// 队列消费权归本类独占：
//   rxQueue 是竞争消费队列，同一队列若有第二个 receive() 消费者，
//   消息会被随机抢走。所以 main.cpp 的 loop() 里不能再调 receive()。
// ============================================================

#include <freertos/FreeRTOS.h>
#include "CommandParser.h"
#include "RelayPolarity.h"
#include "driver/Sht3x.h"
#include "driver/StatusLed.h"
#include "driver/Buzzer.h"
#include "driver/Mq2.h"

class DeviceController {
public:
    static DeviceController& instance();

    // 起控制任务。
    //
    // 栈给 8192（原来是 4096，怀疑偏小）：
    //   本任务栈上要放 MqttMessage(192) + StaticJsonDocument<192>(~200)
    //   + DeviceCommand(16) + 回执 sprintf 缓冲(96)，
    //   再叠加 Serial.printf 内部 vfprintf 的临时占用（可能 1KB 以上）。
    //   4096 在带 printf 的任务里很容易踩线，栈溢出表现为板子直接复位，
    //   日志里看不到任何报错，只有灯闪一下 —— 极难定位，所以宁可给足。
    //   实际余量看 log 里的 [stack] 行，稳定 > 1024 字节才算安全。
    void begin(uint32_t stackSize = 8192, UBaseType_t priority = 3);

    // 继电器的逻辑状态（true = 吸合），与硬件极性无关
    bool relayOn() const { return _relayOn; }

    // —— 外设（全部由本类持有，不做单例）——
    //
    // 为什么不用单例：这些外设只有设备层在用，生命周期跟着设备走，
    // "谁初始化了总线/引脚"只有一个答案；将来要挂第二颗同类器件时
    // 也不用先拆单例。
    Sht3x&     sensor() { return _sensor; }
    StatusLed& led()    { return _led; }
    Buzzer&    buzzer() { return _buzzer; }
    Mq2&       mq2()    { return _mq2; }

    // 初始化 I2C 与温湿度传感器。begin() 里会自动调用；
    // 单独暴露是为了不上 MQTT/不接继电器时也能只测传感器。
    bool beginSensor();

    // ---- 硬件配置：换板子 / 换模块时只需要改这两行 ----

    // 继电器接在哪个 GPIO。
    // ESP32-S3 N16R8 注意事项：
    //   GPIO 33~37 被 Octal PSRAM 占用，不可用；
    //   GPIO 45/46 是 strapping 引脚，上电电平不确定，不能接继电器。
    static constexpr int kRelayPin = 4;

    // 模块的触发极性。
    //   false = 高电平触发（IN 给 HIGH 吸合）
    //   true  = 低电平触发（IN 给 LOW  吸合）← 常见的光耦隔离模块
    // 判断方法：模块上印着"高电平触发"/"低电平触发"，
    //   或看模块上的三极管/光耦型号；实在不确定就先烧一版听声音。
    static constexpr bool kRelayActiveLow = false;

    // 阈值通道数。约定：0 = 温度，1 = 湿度（与上位机设置页对应）。
    // 留到 4 是为将来的电压 / 光照留位置，不为现在的需求过度设计。
    static constexpr int kMaxThresholdChannels = 4;

    // 某通道当前的阈值（供状态上报用）
    bool thresholdOf(int channel, float &lo, float &hi) const;

private:
    // 任务入口必须是静态的：xTaskCreate 只接受 void(*)(void*)，
    // 非静态成员函数带隐含 this，类型对不上。
    // 参数不接收（任务里改用 instance() 取对象），所以不声明形参名。
    static void task(void*);

    void handleCommand(const DeviceCommand& c);
    void applyRelay(int relay);
    void handleRgb(const DeviceCommand& c);

    // 把"逻辑开关"翻译成实际电平。极性只在 kRelayActiveLow 一处定义，
    // 业务代码永远传逻辑值，不直接写 HIGH/LOW —— 避免极性改了却漏改某处。
    void writeRelayPin(bool logicalOn);

    void reportStatus();
    void reportAck(const char* cmdName, bool ok, int relayVal);

    // 阈值持久化（NVS）。
    //
    // 为什么必须持久化：_thresholds 存在 RAM 里，掉电就丢。
    // 工业设备重启后必须恢复配置，否则每次上电都要重新下发一遍，
    // 而且上位机没连上的那段时间设备用的是"没有阈值"的状态。
    void loadThresholds();
    void saveThresholds();

    DeviceController() = default;
    DeviceController(const DeviceController&) = delete;
    DeviceController& operator=(const DeviceController&) = delete;

    // 阈值存储。
    //
    // 为什么设备侧也要存阈值，而不是只在上位机判：
    //   上位机判 = 集中监控、多设备对比、界面报警；
    //   设备判   = 断网时仍能本地动作（继电器保护、蜂鸣器）。
    //   工业系统两边都要有，只靠上位机的话网络一断设备就"瞎了"。
    //   当前只做存储 + 回执，等传感器接入后再加本地比较。
    struct Threshold {
        float lo    = 0.f;
        float hi    = 0.f;
        bool  valid = false;   // 没收到过阈值时为 false，避免拿 0/0 去比较
    };
    Threshold _thresholds[kMaxThresholdChannels];

    // 温湿度传感器实例。放成员而不是全局单例：归属明确、可多实例。
    Sht3x     _sensor;
    StatusLed _led;
    Buzzer    _buzzer;
    Mq2       _mq2;

    volatile bool _relayOn = false;
};
