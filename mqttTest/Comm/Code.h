#ifndef CODE_H
#define CODE_H

#include <QByteArray>
#include "Message.h"

// ===== 编解码：数据（QByteArray） ↔ Message =====
class Code
{
public:
    Code() = default;
    explicit Code(const QByteArray &data);   // 用原始数据构造
    explicit Code(const Message &message);   // 用消息构造


    // 数据 → Message（解析 JSON）
    bool decode(const QByteArray &data);

    // Message → 数据（组装 JSON）
    QByteArray encode();

    // 访问
    Message&       message()       { return _msg; }
    const Message& message() const { return _msg; }
    QByteArray&       data()       { return _data; }
    const QByteArray& data() const { return _data; }

private:
    Message    _msg;      // 消息对象
    QByteArray _data;     // 原始数据
};

#endif // CODE_H
