#include "CommandParser.h"
#include "proto_schema.h"

#include <ArduinoJson.h>
#include <cstring>

namespace cmd {

// ArduinoJson 6 的 StaticJsonDocument：容量在栈上预算，运行期不碰堆。
// 192 字节的容量依据：
//   最长的下行报文是 setThreshold {"cmd":"setThreshold","channel":3,"lo":-10.5,"hi":45.0}
//   = 62 字节文本。ArduinoJson 的容量开销约为文本长度的 1.5~2 倍，
//   （每个键值对都要建一个成员节点，字符串键要存副本），
//   192 是留了一倍余量的保守值，不是拍脑袋。
using JsonDoc = StaticJsonDocument<192>;

namespace {

// 取数值字段，缺字段时用默认值。
//
// 为什么不用 ArduinoJson 的 `doc[key] | fallback` 语法：
//   该语法按"目标类型"分支处理。若 JSON 里是字符串 "1"（上位机把 int
//   编码成字符串的情况），`doc[key] | 0` 会判定为 is<const char*>()，
//   直接返回默认值 0，而不是把 "1" 转成 1 —— 实测确认：
//       as<int>() = 1 / is<const char*>() = 1 / | 0 = 0
//   后果是继电器静默关闭，且没有任何报错。
//   所以这里先用 is<const char*>() 分流，字符串走 as<int>() 显式转换。
int getInt(const JsonDoc& doc, const char* key, int fallback)
{
    const JsonVariantConst v = doc[key];
    if (v.isNull())
        return fallback;
    if (v.is<const char*>()) {
        // 空字符串不能当 0 处理，否则 "relay":"" 会静默关灯
        const char* s = v.as<const char*>();
        if (s == nullptr || s[0] == '\0')
            return fallback;
        return v.as<int>();
    }
    return v.as<int>();
}

float getFloat(const JsonDoc& doc, const char* key, float fallback)
{
    const JsonVariantConst v = doc[key];
    if (v.isNull())
        return fallback;
    if (v.is<const char*>()) {
        const char* s = v.as<const char*>();
        if (s == nullptr || s[0] == '\0')
            return fallback;
        return v.as<float>();
    }
    return v.as<float>();
}

// 颜色分量：钳到 0~255。
// 不能直接 static_cast<uint8_t>(int)，因为 300 会截成 44（模 256），
// 上位机发错值时颜色会莫名其妙跳变，比直接饱和更难排查。
uint8_t clampByte(int v)
{
    if (v < 0)   return 0;
    if (v > 255) return 255;
    return static_cast<uint8_t>(v);
}

} // namespace

ParseResult parse(const char* payload, DeviceCommand& out)
{
    out = DeviceCommand{};   // 先复位，避免调用方复用变量时读到上次的值

    if (payload == nullptr)
        return ParseResult::BadJson;

    JsonDoc doc;
    // 必须判是对象：如果对端发来的是数组或裸数字，deserializeJson 可能成功，
    // 但后面 doc[proto::kFieldCmd] 会返回 undefined。
    const DeserializationError err = deserializeJson(doc, payload);
    if (err || !doc.is<JsonObject>())
        return ParseResult::BadJson;

    const char* cmdName = doc[proto::kFieldCmd] | (const char*)nullptr;
    if (cmdName == nullptr)
        return ParseResult::MissingCmd;

    // ---------------- setRelay ----------------
    if (strcmp(cmdName, proto::kCmdSetRelay) == 0) {
        // 上位机发的 relay 是 int，但也可能收到 "1" 这种字符串形态。
        // ArduinoJson 的 | 语法会自动做数值/字符串互转，这里直接取 int 即可。
        const int v = getInt(doc, proto::kFieldRelay, proto::kRelayOff);
        out.kind  = DeviceCommand::Kind::SetRelay;
        out.relay = (v != 0) ? proto::kRelayOn : proto::kRelayOff;
        return ParseResult::Ok;
    }

    // ---------------- queryStatus ----------------
    if (strcmp(cmdName, proto::kCmdQueryStatus) == 0) {
        out.kind = DeviceCommand::Kind::QueryStatus;
        return ParseResult::Ok;
    }

    // ---------------- setThreshold ----------------
    if (strcmp(cmdName, proto::kCmdSetThreshold) == 0) {
        out.kind    = DeviceCommand::Kind::SetThreshold;
        out.channel = static_cast<uint8_t>(getInt(doc, proto::kFieldChannel, 0));
        out.lo      = getFloat(doc, "lo", 0.f);
        out.hi      = getFloat(doc, "hi", 0.f);
        // 下限 >= 上限 是上位机侧的校验，这里只做兜底：
        // 参数明显非法时视为"指令无效"，回执告诉上位机
        if (!isValidThreshold(out.lo, out.hi)) {
            out.kind = DeviceCommand::Kind::Invalid;
            return ParseResult::Ok;   // JSON 没问题，是指令参数有问题
        }
        return ParseResult::Ok;
    }

    // ---------------- setRgb ----------------
    // 控制板载 WS2812：{"cmd":"setRgb","r":255,"g":0,"b":0}
    if (strcmp(cmdName, proto::kCmdSetRgb) == 0) {
        out.kind = DeviceCommand::Kind::SetRgb;
        out.r = clampByte(getInt(doc, proto::kFieldR, 0));
        out.g = clampByte(getInt(doc, proto::kFieldG, 0));
        out.b = clampByte(getInt(doc, proto::kFieldB, 0));
        return ParseResult::Ok;
    }

    return ParseResult::UnknownCmd;
}

const char* toString(ParseResult r)
{
    switch (r) {
    case ParseResult::Ok:         return "Ok";
    case ParseResult::BadJson:    return "BadJson";
    case ParseResult::MissingCmd: return "MissingCmd";
    case ParseResult::UnknownCmd: return "UnknownCmd";
    }
    return "?";
}

const char* toString(DeviceCommand::Kind k)
{
    switch (k) {
    case DeviceCommand::Kind::Invalid:      return "Invalid";
    case DeviceCommand::Kind::SetRelay:     return "SetRelay";
    case DeviceCommand::Kind::QueryStatus:  return "QueryStatus";
    case DeviceCommand::Kind::SetThreshold: return "SetThreshold";
    case DeviceCommand::Kind::SetRgb:       return "SetRgb";
    }
    return "?";
}

} // namespace cmd
