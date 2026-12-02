#pragma once
// ============================================================
// 【文件归属】负责人：袁霖（上下位机协议约定）
// 这是 Qt 上位机与 ESP32 下位机唯一共享的协议文件。
//
// 为什么只共享字段名常量、不共享结构体：
//   1. 上位机 protocol/proto_message.h 里用的是 std::string，
//      进 FreeRTOS 队列会被按位拷贝 → 内部堆指针被复制 → 出队后野指针。
//      这类崩溃在板子上表现为随机 Guru Meditation，极难复现。
//   2. 上位机侧是 QString，下位机侧只能是 char*，类型天然对不上。
//   3. 结构体各写一份，字段类型不一致时编译器不会报错，只会悄悄错位；
//      而字符串常量错一个字母就是通信直接失败，问题会立即暴露。
//
// 特点：纯 constexpr const char*，零运行时开销、零堆分配。
// 两端都 #include 它，字段名就不会漂移。
// ============================================================

namespace proto {

// ---------- Topic（与上位机 AppMannager 里的 TOPIC_* 对应）----------
constexpr const char* kTopicTelemetry = "device/esp32/telemetry";  // 设备 → 上位机
constexpr const char* kTopicStatus    = "device/esp32/status";     // 设备 → 上位机（在线状态 / 指令回执）
constexpr const char* kTopicCmd       = "device/esp32/cmd";        // 上位机 → 设备

// ---------- 字段名 ----------
constexpr const char* kFieldDeviceId = "deviceId";
constexpr const char* kFieldTs       = "ts";
constexpr const char* kFieldCmd      = "cmd";
constexpr const char* kFieldRelay    = "relay";
constexpr const char* kFieldTemp     = "temp";
constexpr const char* kFieldHumi     = "humi";
constexpr const char* kFieldVolt     = "volt";
constexpr const char* kFieldGas      = "gas";           // MQ-2 可燃气体
constexpr const char* kFieldDiffPressure = "diffPressure"; // SDP810 微差压
constexpr const char* kFieldStatus   = "status";
constexpr const char* kFieldOk       = "ok";        // 指令执行结果
constexpr const char* kFieldChannel  = "channel";   // 阈值通道

// 板载 RGB（WS2812）颜色分量，取值 0~255
constexpr const char* kFieldR        = "r";
constexpr const char* kFieldG        = "g";
constexpr const char* kFieldB        = "b";

// ---------- 指令名 ----------
constexpr const char* kCmdSetRelay     = "setRelay";
constexpr const char* kCmdQueryStatus  = "queryStatus";
constexpr const char* kCmdSetThreshold = "setThreshold";
constexpr const char* kCmdSetRgb       = "setRgb";

// ---------- 状态值 ----------
constexpr const char* kStatusOnline  = "online";
constexpr const char* kStatusOffline = "offline";

// ---------- 继电器语义 ----------
// 与上位机 Message.relay 保持同一约定：1 = 吸合（开），0 = 断开（关）
constexpr int kRelayOff = 0;
constexpr int kRelayOn  = 1;

} // namespace proto
