#pragma once
// ============================================================
// 【文件归属】负责人：袁霖
// 指令解析：JSON 文本 → DeviceCommand
//
// 之所以单独拆成一个 .h/.cpp，而不是塞进 DeviceController：
//   解析是整个业务链路里最容易写错、也最适合单测的一环
//   （字段缺失、类型错、指令名拼错、缓冲区边界）。
//   做成纯函数（不碰硬件、不碰队列、不依赖 Arduino.h），
//   就能在 PC 上用 native 平台直接跑断言，不用烧板子。
// ============================================================

#include <cstdint>

// 业务指令（纯 POD，零堆，可直接跨任务传递）
struct DeviceCommand {
    enum class Kind : uint8_t { Invalid = 0, SetRelay, QueryStatus, SetThreshold, SetRgb };

    Kind    kind    = Kind::Invalid;
    int     relay   = 0;      // SetRelay 用：0 = 关，1 = 开
    uint8_t channel = 0;      // SetThreshold 用：阈值通道号
    float   lo      = 0.f;    // SetThreshold 用：下限
    float   hi      = 0.f;    // SetThreshold 用：上限

    // SetRgb 用：颜色分量 0~255
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
};

namespace cmd {

// 阈值是否合法：下限必须严格小于上限。
//
// 抽成 constexpr 纯函数的原因：这个判断有三个地方要用 ——
//   1. 解析上行指令时（parse）
//   2. 从 NVS 恢复阈值时（存进去的值可能是旧版本/被篡改的）
//   3. PC 端单测
// 三处各写一遍 if (lo >= hi) 迟早会有一处写反。
constexpr bool isValidThreshold(float lo, float hi)
{
    return lo < hi;
}

// 解析结果
enum class ParseResult : uint8_t {
    Ok = 0,        // 解析成功，out 有效
    BadJson,       // 不是合法 JSON 对象
    MissingCmd,    // 有 JSON 但没有 cmd 字段
    UnknownCmd,    // cmd 字段存在，但不是我们认识的指令
};

// 解析一条指令。out 的 kind 在失败时为 Invalid。
//
// 为什么返回枚举而不是 bool：
//   BadJson / MissingCmd 属于"上位机发错了"，静默丢弃即可；
//   UnknownCmd 属于"协议版本不一致"，值得回一条错误让上位机知道。
//   两者处理策略不同，所以必须能区分。
ParseResult parse(const char* payload, DeviceCommand& out);

// 枚举 → 字符串（日志用）
const char* toString(ParseResult r);
const char* toString(DeviceCommand::Kind k);

} // namespace cmd
