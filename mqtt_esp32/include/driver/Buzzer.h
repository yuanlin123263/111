#pragma once
// ============================================================
// 【文件归属】负责人：袁霖
// 有源蜂鸣器（给高电平即响，频率由器件固定）
//
// 为什么做成非阻塞：
//   报警时要"响 3 声停 2 秒"，用 delay() 会卡住整个循环，
//   MQTT 保活、Modbus 轮询、传感器采样全部跟着停。
//   所以这里是状态机：beep() 只登记次数，update() 里按 millis()
//   翻转电平，调用方每轮都调一次 update() 即可。
//
// 硬件：3 脚模块（VCC/GND/I-O）直接接 GPIO；2 脚裸件要注意电流，
//       超过 20mA 必须用三极管（S8550/2N2222 + 1k 基极电阻）。
// ============================================================

#include <cstdint>

class Buzzer {
public:
    static constexpr int kPin = 6;      // 空闲脚；4/5/8/9/16/17/48 已被占用

    void begin(int pin = kPin);

    // 响 times 声，每声 onMs 毫秒、间隔 offMs 毫秒（非阻塞）
    void beep(uint8_t times = 1, uint16_t onMs = 120, uint16_t offMs = 120);

    // 手动长响 / 停止（会中断正在进行的 beep 序列）
    void on();
    void off();

    // 必须周期调用（放在任务循环或 loop 里），内部按时间翻转电平
    void update();

    bool busy() const { return _left > 0; }

private:
    void writeLevel(bool high);

    int      _pin     = kPin;
    bool     _ready   = false;
    bool     _levelOn = false;   // 当前是否处于"响"的相位
    uint8_t  _left    = 0;       // 还要响几声；0 表示空闲
    uint16_t _onMs    = 120;
    uint16_t _offMs   = 120;
    uint32_t _nextMs  = 0;       // 下次翻转的时刻
};
