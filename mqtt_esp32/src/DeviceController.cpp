#include "DeviceController.h"
#include "AppManager.h"
#include "driver/StatusLed.h"
#include "proto_schema.h"
#include "ModbusSlave.h"

#include <Arduino.h>
#include <Preferences.h>

// 硬件配置常量在这里给出类外定义（C++17 起 inline 变量已可用，
// 但静态 constexpr 成员在需要取地址/Odr-use 时仍需定义，写上更稳妥）
constexpr int  DeviceController::kRelayPin;
constexpr bool DeviceController::kRelayActiveLow;

DeviceController& DeviceController::instance()
{
    static DeviceController inst;
    return inst;
}

void DeviceController::begin(uint32_t stackSize, UBaseType_t priority)
{
    writeRelayPin(false);
    pinMode(kRelayPin, OUTPUT);
    _relayOn = false;
    loadThresholds();

    // 板载 RGB 初始化
    StatusLed::probeCandidates();
    _led.begin();
    _led.off();

    // 蜂鸣器与气体传感器：失败也继续跑，不能因为一个外设没接就让整机起不来
    _buzzer.begin();
    _mq2.begin();

    // 传感器初始化：失败也继续跑，遥测里对应字段缺省不上报，
    // 不能因为一颗传感器没接就让整台设备起不来。
    beginSensor();

    // Modbus 从站初始化（地址 1，DE=GPIO5）
    //ModbusSlave::instance().begin(1, 5);

    xTaskCreate(task, "device", stackSize, nullptr, priority, nullptr);
}

bool DeviceController::beginSensor()
{
    // 引脚与地址在这里定：换板子只改这一行，业务代码不用动。
    return _sensor.begin(/*sda=*/8, /*scl=*/9, /*addr=*/0x44);
}

void DeviceController::task(void*)
{
    auto&     self = DeviceController::instance();
    auto&     mqtt = AppManager::instance().mqtt();
    auto&     mb   = ModbusSlave::instance();
    MqttMessage msg;

    for (;;) {
        // ---- Modbus 从站轮询（必须高频，≤1ms）----
        mb.task();

        // ---- Modbus 线圈同步：主站写继电器 → 同步到本地状态 ----
        const bool mbRelay = mb.coilRelay();
        if (mbRelay != self._relayOn) {
            self.applyRelay(mbRelay ? proto::kRelayOn : proto::kRelayOff);
            if (self._relayOn)
                self._led.setColor(0, 80, 0);
            else
                self._led.off();
            Serial.printf("[Modbus] 线圈同步: relay=%d\n", self._relayOn);
        }
        mb.setDiscreteRelay(self._relayOn);

        // ---- 刷新遥测寄存器（模拟值，等传感器接入后替换）----
        mb.updateTelemetry(
            (uint16_t)(random(0, 500)),      // gas  0~500
            (uint16_t)(200 + random(0, 150)), // temp ×10: 20.0~35.0°C
            (uint16_t)(400 + random(0, 400)), // humi ×10: 40.0~80.0%
            (uint16_t)(20 + random(0, 40))    // diffP ×10: 2.0~6.0 Pa
        );

        // ---- MQTT 指令消费 ----
        if (!mqtt.receive(msg, 100))
            continue;

        Serial.printf("[Cmd] payload=%s\n", msg.payload);

        DeviceCommand c;
        const cmd::ParseResult r = cmd::parse(msg.payload, c);

        switch (r) {
        case cmd::ParseResult::Ok:
            self.handleCommand(c);
            break;

        case cmd::ParseResult::UnknownCmd:
            // 协议版本不一致：回一条错误，让上位机看得见
            Serial.println("[Cmd] 未知指令");
            self.reportAck("unknown", false, -1);
            break;

        case cmd::ParseResult::BadJson:
        case cmd::ParseResult::MissingCmd:
            // 对端发错格式：静默丢弃，不打回执（否则错误报文会引来更多报文）
            Serial.printf("[Cmd] 丢弃：%s\n", cmd::toString(r));
            break;
        }

        // 栈余量：uxTaskGetStackHighWaterMark 返回的是"历史最小剩余量"，
        // 单位是 StackType_t（ESP32 上 4 字节），所以要乘 sizeof 换算成字节。
        // 这是判断"栈够不够"的唯一可靠手段 —— 靠算容易漏掉 printf 的内部占用。
        Serial.printf("[stack] 历史最小剩余 %u 字节\n",
                      (unsigned)(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t)));
    }
}

void DeviceController::handleCommand(const DeviceCommand& c)
{
    switch (c.kind) {
    case DeviceCommand::Kind::SetRelay:
        applyRelay(c.relay);
        break;
    case DeviceCommand::Kind::SetRgb:
        handleRgb(c);
        break;

    case DeviceCommand::Kind::QueryStatus:
        reportStatus();
        break;

    case DeviceCommand::Kind::SetThreshold:
        // 阈值下发：存起来 + 回执。
        //
        // 为什么必须回执成功/失败，而不是一律 true：
        //   通道号越界、lo >= hi 这类是上位机发错了，
        //   设备静默接受会让界面以为设置生效，实际设备用的是旧值。
        //   现场表现是"设了阈值但报警还是按老的报"，极难定位。
        if (c.channel >= kMaxThresholdChannels || !cmd::isValidThreshold(c.lo, c.hi)) {
            Serial.printf("[Cmd] setThreshold 参数非法 ch=%u lo=%.1f hi=%.1f\n",
                          c.channel, c.lo, c.hi);
            reportAck(proto::kCmdSetThreshold, false, -1);
            break;
        }

        {
            // 值没变就不写 NVS：Flash 有擦写寿命（约 10 万次），
            // 上位机重复下发同一组阈值（比如每次点保存）不该消耗它。
            const Threshold &old = _thresholds[c.channel];
            const bool changed = !old.valid
                              || old.lo != c.lo
                              || old.hi != c.hi;

            _thresholds[c.channel].lo    = c.lo;
            _thresholds[c.channel].hi    = c.hi;
            _thresholds[c.channel].valid = true;

            if (changed)
                saveThresholds();

            Serial.printf("[Cmd] setThreshold ch=%u lo=%.1f hi=%.1f %s\n",
                          c.channel, c.lo, c.hi,
                          changed ? "已存储" : "（值未变，跳过写入）");
        }
        reportAck(proto::kCmdSetThreshold, true, -1);
        break;

    case DeviceCommand::Kind::Invalid:
        // parse() 判定参数非法（如 lo >= hi）
        reportAck(proto::kCmdSetThreshold, false, -1);
        break;
    }
}

void DeviceController::applyRelay(int relay)
{
    _relayOn = (relay == proto::kRelayOn);
    writeRelayPin(_relayOn);
    Serial.printf("[Relay] GPIO%d -> %s\n", kRelayPin, _relayOn ? "ON" : "OFF");
    // 板载 RGB 同步显示继电器状态：
    //   绿 = 吸合（开），灭 = 断开（关）
    // 这条对调试很关键 —— 没接外接负载时，它是判断
    // 「指令到底有没有走到驱动层」的唯一肉眼可见证据。
    if (_relayOn)
        _led.setColor(0, 80, 0);
    else
        _led.off();
    reportAck(proto::kCmdSetRelay, true, _relayOn ? proto::kRelayOn : proto::kRelayOff);
}

void DeviceController::handleRgb(const DeviceCommand& c)
{
    _led.setColor(c.r, c.g, c.b);
    Serial.printf("[Led] RGB = (%u,%u,%u)\n", c.r, c.g, c.b);
    reportAck(proto::kCmdSetRgb, true, -1);
}

void DeviceController::writeRelayPin(bool logicalOn)
{
    // 极性转换只在 relay::levelFor 一处实现（可单测），
    // 这里只负责把结果落到引脚。
    const bool high = relay::levelFor(logicalOn, kRelayActiveLow);
    digitalWrite(kRelayPin, high ? HIGH : LOW);
}

bool DeviceController::thresholdOf(int channel, float &lo, float &hi) const
{
    if (channel < 0 || channel >= kMaxThresholdChannels)
        return false;
    if (!_thresholds[channel].valid)
        return false;

    lo = _thresholds[channel].lo;
    hi = _thresholds[channel].hi;
    return true;
}

void DeviceController::loadThresholds()
{
    Preferences p;
    // readOnly=true：只是读，不产生写入，不会消耗擦写寿命
    if (!p.begin("thr", /*readOnly=*/true)) {
        Serial.println("[NVS] 阈值区不存在（首次启动），使用默认值");
        return;
    }

    int restored = 0;
    for (int i = 0; i < kMaxThresholdChannels; ++i) {
        char kLo[8], kHi[8], kV[8];
        snprintf(kLo, sizeof(kLo), "lo%d", i);
        snprintf(kHi, sizeof(kHi), "hi%d", i);
        snprintf(kV,  sizeof(kV),  "v%d",  i);

        // 没写过的通道直接跳过，不要先去读 lo/hi。
        // Preferences 对不存在的键会打一行红字：
        //     [E][Preferences.cpp:503] getBytesLength(): nvs_get_blob len fail: lo2 NOT_FOUND
        // 4 个通道里只有 2 个用过，每次开机就白刷 4 行"错误"，现场排查时
        // 会把真正的报错淹掉。
        const bool valid = p.getBool(kV, false);
        if (!valid)
            continue;

        const float lo = p.getFloat(kLo, 0.f);
        const float hi = p.getFloat(kHi, 0.f);

        // 从 NVS 读出来的值也要重新校验：
        // 可能是旧版固件写的、或者分区被别的东西动过。
        // 不加这一步的话，一个坏值会让设备永久带着非法阈值运行。
        if (cmd::isValidThreshold(lo, hi)) {
            _thresholds[i].lo    = lo;
            _thresholds[i].hi    = hi;
            _thresholds[i].valid = true;
            ++restored;
            Serial.printf("[NVS] 恢复阈值 ch%d: %.1f ~ %.1f\n", i, lo, hi);
        } else {
            Serial.printf("[NVS] ch%d 的阈值非法（%.1f ~ %.1f），已丢弃\n", i, lo, hi);
        }
    }
    p.end();

    Serial.printf("[NVS] 阈值恢复完成，有效通道 %d 个\n", restored);
}

void DeviceController::saveThresholds()
{
    Preferences p;
    if (!p.begin("thr", /*readOnly=*/false)) {
        Serial.println("[NVS] 打开阈值区失败，本次设置不会持久化");
        return;
    }

    for (int i = 0; i < kMaxThresholdChannels; ++i) {
        if (!_thresholds[i].valid)
            continue;

        char kLo[8], kHi[8], kV[8];
        snprintf(kLo, sizeof(kLo), "lo%d", i);
        snprintf(kHi, sizeof(kHi), "hi%d", i);
        snprintf(kV,  sizeof(kV),  "v%d",  i);

        p.putFloat(kLo, _thresholds[i].lo);
        p.putFloat(kHi, _thresholds[i].hi);
        p.putBool(kV, true);
    }
    p.end();
}

void DeviceController::reportStatus()
{
    char buf[96];
    snprintf(buf, sizeof(buf),
             "{\"%s\":\"%s\",\"%s\":%d}",
             proto::kFieldStatus, proto::kStatusOnline,
             proto::kFieldRelay,  _relayOn ? proto::kRelayOn : proto::kRelayOff);
    AppManager::instance().mqtt().post(proto::kTopicStatus, buf);
}

void DeviceController::reportAck(const char* cmdName, bool ok, int relayVal)
{
    // 回执用定长 buffer。不用 ArduinoJson 序列化：
    //   一条回执只有三个字段，静态格式化比构造 document 更快、更省栈。
    char buf[96];
    if (relayVal >= 0) {
        snprintf(buf, sizeof(buf),
                 "{\"%s\":\"%s\",\"%s\":%s,\"%s\":%d}",
                 proto::kFieldCmd, cmdName,
                 proto::kFieldOk,  ok ? "true" : "false",
                 proto::kFieldRelay, relayVal);
    } else {
        snprintf(buf, sizeof(buf),
                 "{\"%s\":\"%s\",\"%s\":%s}",
                 proto::kFieldCmd, cmdName,
                 proto::kFieldOk,  ok ? "true" : "false");
    }
    AppManager::instance().mqtt().post(proto::kTopicStatus, buf);
    Serial.printf("[Ack] %s\n", buf);
}
