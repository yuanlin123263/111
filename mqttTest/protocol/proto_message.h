#ifndef PROTOCOL_MESSAGE_H
#define PROTOCOL_MESSAGE_H

// ===== 共享协议（Qt / ESP32 通用）=====
// 只用 C++ 标准库（std::string / std::variant），不依赖 Qt / Arduino
//
// 文件名带 proto_ 前缀的原因：
// Comm/ 目录下已有 Message.h（Qt 侧的 QML 用消息体），
// 两者都叫 message.h，而 CMake 把 Comm 和 protocol 都加进了 include 路径，
// Windows 文件系统大小写不敏感，#include "Message.h" 命中哪个取决于搜索顺序。
// 改名后彻底消除歧义。
#include <string>
#include <variant>
#include <cstdint>

// ---------- 遥测 ----------
struct TelemetryMessage
{
    std::string deviceId;
    int64_t ts = 0;
    float temp = 0.f;
    float humi = 0.f;
    float volt = 0.f;
};

// ---------- 状态 ----------
struct StatusMessage
{
    std::string deviceId;
    int64_t ts = 0;
    std::string status;          // "online" / "offline"
};

// ---------- 指令 ----------
struct CommandMessage
{
    std::string cmd;             // "setRelay"
    int relay = 0;
};

// ---------- 统一类型 ----------
using Message = std::variant<TelemetryMessage, StatusMessage, CommandMessage>;

#endif // PROTOCOL_MESSAGE_H
