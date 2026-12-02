#include "appmannager.h"
#include "devicemodel.h"
#include "Code.h"

AppMannager& AppMannager::getInstance()
{
    static AppMannager instance;
    return instance;
}

AppMannager::AppMannager()
{
    // 构造即接线：MqttConnection 收到的原始报文直接进 DeviceModel 解码
    // 两者都是函数内静态单例，析构顺序不确定，
    // 但它们之间只是 QObject 信号连接，断连本身是安全的
    DeviceModel::getInstance().attach(&_mqtt);
}

void AppMannager::subscribeAll()
{
    _mqtt.subscribe(TOPIC_TELEMETRY);
    _mqtt.subscribe(TOPIC_STATUS);
}

void AppMannager::setRelay(int relay)
{
    // 走 Code 编码而不是在 QML 里手写 JSON.stringify：
    // 字段名只在 Comm/Code.cpp 一处定义，避免各页面格式漂移
    Message msg;
    msg.cmd      = QStringLiteral("setRelay");
    msg.relay    = relay;
    msg.hasRelay = true;      // 不设的话 encode() 不会输出 relay

    Code code(msg);

    // 先登记"等待回执"再发布：设备可能在 publish 返回前就回了回执
    // （本地 broker / 局域网延迟极低时确实会发生），
    // 顺序反了会出现"回执先到、pending 后置"，按钮永远停在等待态。
    DeviceModel::getInstance().beginCommand(msg.cmd);

    _mqtt.publish(TOPIC_CMD, QString::fromUtf8(code.encode()));
}

void AppMannager::setRgb(int r, int g, int b)
{
    Message msg;
    msg.cmd    = QStringLiteral("setRgb");
    msg.r      = qBound(0, r, 255);
    msg.g      = qBound(0, g, 255);
    msg.b      = qBound(0, b, 255);
    msg.hasRgb = true;

    Code code(msg);

    DeviceModel::getInstance().beginCommand(msg.cmd);
    _mqtt.publish(TOPIC_CMD, QString::fromUtf8(code.encode()));
}

void AppMannager::setThreshold(int channel, double lo, double hi)
{
    publishThreshold(channel, lo, hi, /*trackPending=*/true);
}

void AppMannager::pushThresholds(double tMin, double tMax,
                                 double hMin, double hMax)
{
    // 先做一次和设备端一致的合法性检查：lo 必须 < hi。
    // 上位机侧的 applyThresholds 已经查过一遍，但那是本地判定用的；
    // 下发路径可能被单独调用（比如将来做"恢复默认"），这里再挡一次，
    // 免得把注定被设备拒绝的报文发出去。
    if (tMin >= tMax || hMin >= hMax)
        return;

    publishThreshold(0, tMin, tMax, /*trackPending=*/true);   // 温度
    publishThreshold(1, hMin, hMax, /*trackPending=*/false);  // 湿度
}

void AppMannager::publishThreshold(int channel, double lo, double hi, bool trackPending)
{
    Message msg;
    msg.cmd          = QStringLiteral("setThreshold");
    msg.channel      = channel;
    msg.lo           = lo;
    msg.hi           = hi;
    msg.hasThreshold = true;

    Code code(msg);

    if (trackPending)
        DeviceModel::getInstance().beginCommand(msg.cmd);

    _mqtt.publish(TOPIC_CMD, QString::fromUtf8(code.encode()));
}
