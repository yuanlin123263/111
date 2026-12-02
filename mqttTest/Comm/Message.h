#ifndef MESSAGE_H
#define MESSAGE_H

#include <QString>

// ===== 纯数据：消息字段（只定义状态，不含解析/组装）=====
// 解析/组装由 Code 类负责
//
// 为什么拆成 hasTemp / hasHumi / hasVolt 三个标志而不是一个 hasTelemetry：
// 设备可能只上报部分字段（例如只发 temp），用单个 bool 无法区分
// "字段缺失"和"字段值真的是 0"，历史曲线会被插进假的 0 值。
struct Message
{
    // 通用
    QString deviceId;
    qint64  ts = 0;

    // 遥测（三指标：可燃气体 / 温湿度 / 微差压）
    double temp = 0.0;
    double humi = 0.0;
    double volt = 0.0;
    double gas  = 0.0;      // MQ-2 可燃气体浓度（ADC 读数映射后的相对值）
    double diffPressure = 0.0;  // SDP810 微差压（Pa）

    // 状态
    QString status;        // "online" / "offline"

    // 指令
    QString cmd;           // "setRelay" / "setRgb" / ...
    int     relay = 0;

    // 指令参数的存在性标志。
    //
    // 为什么 relay 也要加 hasRelay：
    //   原来 encode() 只要 cmd 非空就无条件输出 relay，
    //   导致 setRgb 报文里会多带一个无意义的 "relay":0。
    //   这与遥测的 hasTemp 是同一个道理 —— 只输出真的有值的字段。
    bool hasRelay = false;

    // RGB 颜色分量（板载 WS2812 / RGB 灯带），0~255
    int  r = 0;
    int  g = 0;
    int  b = 0;
    bool hasRgb = false;

    // 阈值（setThreshold）：通道 0 = 温度，1 = 湿度
    int    channel = 0;
    double lo      = 0.0;
    double hi      = 0.0;
    bool   hasThreshold = false;

    // 指令执行结果（下位机回执）
    //
    // 为什么需要 hasOk 而不是直接看 ok：
    //   上行遥测报文里没有 ok 字段，若只用一个 bool，"设备没回执"
    //   和"设备回了失败"会被混成同一个状态（都是 false），
    //   UI 就无法区分"还在等"和"确实失败了"。
    bool    ok    = false;
    bool    hasOk = false;

    // —— 字段存在性 ——
    bool hasTemp = false;
    bool hasHumi = false;
    bool hasVolt = false;
    bool hasGas  = false;
    bool hasDiffPressure = false;

    bool hasTelemetry() const { return hasTemp || hasHumi || hasVolt || hasGas || hasDiffPressure; }
};

#endif // MESSAGE_H
