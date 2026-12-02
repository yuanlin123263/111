#ifndef APPMANNAGER_H
#define APPMANNAGER_H

#include <QObject>
#include <QString>
#include <QQmlEngine>
#include "mqttconnection.h"

// 全局单例：统一持有/管理各模块（MqttConnection + DeviceModel）
//
// 为什么要有这一层：
// DeviceModel 是 QML 单例，MqttConnection 是 QML 类型，
// 两者互相不知道对方存在。由 AppMannager 在构造时做一次 attach，
// 把"连接层"和"数据层"接起来，避免在 QML 里手写 Connections。
class AppMannager : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(MqttConnection* mqtt READ mqtt CONSTANT)

public:
    static AppMannager& getInstance();

    // QML 单例工厂（QML_SINGLETON 要求）
    //
    // 【第三个参数 CreatorOwnership 必须写】
    // 返回的是函数内静态对象的地址，不是 new 出来的堆对象。
    // Qt 默认认为工厂返回的对象归 QQmlEngine 所有，会在引擎析构时
    // 调 delete —— 对静态对象 delete 会直接把堆搞坏：
    //     Critical error detected c0000374（HEAP CORRUPTION）
    //     崩溃点落在 QQmlEnginePrivate::SingletonInstances::clear()
    // 传 CppOwnership 明确告诉引擎"这个对象不归你管"，它就不会去删。
    static AppMannager* create(QQmlEngine *, QJSEngine *) {
        static AppMannager instance;
        QQmlEngine::setObjectOwnership(&instance, QQmlEngine::CppOwnership);
        return &instance;
    }

    MqttConnection* mqtt() { return &_mqtt; }

    // ================= 主题定义（集中在这里，改一处即可） =================
    // 设备 → 上位机：遥测数据
    static constexpr const char* TOPIC_TELEMETRY = "device/esp32/telemetry";
    // 设备 → 上位机：设备状态（online / offline，retain）
    static constexpr const char* TOPIC_STATUS    = "device/esp32/status";
    // 上位机 → 设备：控制指令（只发布，不订阅）
    static constexpr const char* TOPIC_CMD       = "device/esp32/cmd";

    // 订阅所有"上行"主题（连接成功后调用；重连后 MqttConnection 会自动重订）
    Q_INVOKABLE void subscribeAll();

    // 发布继电器控制指令，格式与协议定义保持一致
    // 统一从这里发出，避免各页面各写一份 JSON 导致格式漂移
    Q_INVOKABLE void setRelay(int relay);

    // 发布 RGB 颜色指令（板载 WS2812 / RGB 灯带）。
    // 三个分量内部钳到 0~255：QML 的滑块可能给出越界值，
    // 在这里统一收敛，不要指望设备端容错。
    Q_INVOKABLE void setRgb(int r, int g, int b);

    // 下发单通道阈值。channel：0 = 温度，1 = 湿度。
    Q_INVOKABLE void setThreshold(int channel, double lo, double hi);

    // 一次下发温度和湿度两组阈值（设置页的调用方式）。
    //
    // 为什么是一个入口而不是让 QML 连调两次 setThreshold：
    //   连调两次会让 beginCommand() 执行两次，第二条指令把第一条的
    //   回执计时重置，回执和指令的对应关系就乱了。
    //   这里只在第一条上挂 pending，第二条只发不等确认。
    Q_INVOKABLE void pushThresholds(double tMin, double tMax,
                                    double hMin, double hMax);

private:
    AppMannager();
    AppMannager(const AppMannager&) = delete;
    AppMannager(const AppMannager&&) = delete;
    AppMannager& operator=(const AppMannager&) = delete;
    AppMannager& operator=(const AppMannager&&) = delete;

    MqttConnection _mqtt;

    // 真正发报文的地方。trackPending=false 用于"一次操作多条报文"的场景，
    // 只让第一条进入等待回执状态。
    void publishThreshold(int channel, double lo, double hi, bool trackPending);
};

#endif // APPMANNAGER_H
