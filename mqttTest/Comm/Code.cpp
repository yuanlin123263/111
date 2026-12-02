#include "Code.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

// ===== 数据 → Message（解析）=====
bool Code::decode(const QByteArray &data)
{
    _data = data;

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return false;

    const QJsonObject obj = doc.object();

    _msg = Message();   // 重置

    _msg.deviceId = obj.value("deviceId").toString();
    _msg.ts       = static_cast<qint64>(obj.value("ts").toDouble());

    // 遥测字段（逐个标记存在性，缺失与 0 值要能区分）
    if (obj.contains("temp")) { _msg.temp = obj.value("temp").toDouble(); _msg.hasTemp = true; }
    if (obj.contains("humi")) { _msg.humi = obj.value("humi").toDouble(); _msg.hasHumi = true; }
    if (obj.contains("volt")) { _msg.volt = obj.value("volt").toDouble(); _msg.hasVolt = true; }
    if (obj.contains("gas"))  { _msg.gas  = obj.value("gas").toDouble();  _msg.hasGas  = true; }
    if (obj.contains("diffPressure")) { _msg.diffPressure = obj.value("diffPressure").toDouble(); _msg.hasDiffPressure = true; }

    // 状态
    _msg.status = obj.value("status").toString();

    // 指令
    _msg.cmd = obj.value("cmd").toString();

    if (obj.contains("relay")) {
        _msg.relay    = obj.value("relay").toInt();
        _msg.hasRelay = true;
    }

    // RGB 分量：只要有一个存在就认为这条报文带了颜色，
    // 缺失的分量保持 0（例如 {"r":255} 等价于纯红）
    if (obj.contains("r") || obj.contains("g") || obj.contains("b")) {
        _msg.r      = obj.value("r").toInt();
        _msg.g      = obj.value("g").toInt();
        _msg.b      = obj.value("b").toInt();
        _msg.hasRgb = true;
    }

    // 阈值：channel / lo / hi 任一存在即视为阈值报文
    if (obj.contains("channel") || obj.contains("lo") || obj.contains("hi")) {
        _msg.channel      = obj.value("channel").toInt();
        _msg.lo           = obj.value("lo").toDouble();
        _msg.hi           = obj.value("hi").toDouble();
        _msg.hasThreshold = true;
    }

    // 指令执行结果（下位机回执，如 {"cmd":"setRelay","ok":true,"relay":1}）
    // 用 contains 判存在性：遥测报文没有这个字段，不能默认成 false 当成"执行失败"
    if (obj.contains("ok")) {
        _msg.ok    = obj.value("ok").toBool();
        _msg.hasOk = true;
    }

    return true;
}

// ===== Message → 数据（组装）=====
QByteArray Code::encode()
{
    QJsonObject obj;

    // deviceId / ts 只在真有值时才输出。
    //
    // 它们是"遥测 / 状态"报文的元信息，对下行指令没有意义。原来无条件输出，
    // 导致 setRelay 的实际报文是：
    //     {"deviceId":"","ts":0,"cmd":"setRelay","relay":1}
    // 两个问题：
    //   1. 设备端解析时多做两次无用判断；
    //   2. 空串和 0 在语义上会被误读成"设备真的报了空 ID / 时间戳 0"。
    //      这与 temp/humi/volt 用 hasXxx 标志区分"缺失"和"值为 0"是同一个道理，
    //      只是这两个字段没有"0 是有效值"的情况，所以直接用判空更简单。
    if (!_msg.deviceId.isEmpty())
        obj["deviceId"] = _msg.deviceId;
    if (_msg.ts != 0)
        obj["ts"] = static_cast<double>(_msg.ts);

    // 遥测字段（只输出实际存在的字段，避免把"设备没报"变成"设备报了 0"）
    if (_msg.hasTemp) obj["temp"] = _msg.temp;
    if (_msg.hasHumi) obj["humi"] = _msg.humi;
    if (_msg.hasVolt) obj["volt"] = _msg.volt;
    if (_msg.hasGas)  obj["gas"]  = _msg.gas;
    if (_msg.hasDiffPressure) obj["diffPressure"] = _msg.diffPressure;

    // 状态
    if (!_msg.status.isEmpty())
        obj["status"] = _msg.status;

    // 指令
    if (!_msg.cmd.isEmpty())
        obj["cmd"] = _msg.cmd;

    // 指令参数：各字段独立判存在性。
    // 之前 relay 是无条件输出的（只要 cmd 非空），
    // 导致 setRgb 报文里会多带一个无意义的 "relay":0。
    if (_msg.hasRelay)
        obj["relay"] = _msg.relay;

    if (_msg.hasRgb) {
        obj["r"] = _msg.r;
        obj["g"] = _msg.g;
        obj["b"] = _msg.b;
    }

    // 阈值：channel 必须一起输出，否则设备端不知道是哪个通道
    if (_msg.hasThreshold) {
        obj["channel"] = _msg.channel;
        obj["lo"]      = _msg.lo;
        obj["hi"]      = _msg.hi;
    }

    // 指令执行结果（回执报文才有）
    if (_msg.hasOk)
        obj["ok"] = _msg.ok;

    _data = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    return _data;
}

Code::Code(const QByteArray &data) : _data(data){}

Code::Code(const Message &message) : _msg(message){}
