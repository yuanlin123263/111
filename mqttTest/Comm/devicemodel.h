#ifndef DEVICEMODEL_H
#define DEVICEMODEL_H

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVector>
#include <QHash>
#include <QQmlEngine>
#include <QJSEngine>

#include "Message.h"

class MqttConnection;
class QTimer;

// ===== 数据中枢（主线程）：MQTT 原始报文 → Code 解码 → QML 可绑定属性 =====
//
// 设计取舍：
// 1. 为什么放在 C++ 而不是 QML
//    之前 Main.qml 用 JSON.parse 手工解、在 onRawMessage 里判报警，
//    导致三处各自维护同一套字段名。放这里后 QML 只做展示。
// 2. 历史曲线用 QVector 而不是 QVariantList
//    QVariantList 每次 append 都是整体拷贝 + 重建 JS 数组，
//    300 点 * 1Hz 会持续产生垃圾。内部用 QVector 存储，
//    只在数据变化时才转一次 QVariantList 推给 QML。
// 3. 报警用边沿触发 + 死区
//    单纯比较阈值会导致超限期间每条遥测都产生一条报警（1 小时 3600 条）。
//    这里只在"从正常变成超限"时产生一次，且回落到 (阈值 - 死区) 才复位，
//    防止数值在阈值附近抖动时反复报警。
class DeviceModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // —— 实时数据（三指标：可燃气体 / 温湿度 / 微差压）——
    Q_PROPERTY(QString deviceStatus READ deviceStatus NOTIFY deviceStatusChanged)
    Q_PROPERTY(double  temp READ temp NOTIFY telemetryChanged)
    Q_PROPERTY(double  humi READ humi NOTIFY telemetryChanged)
    Q_PROPERTY(double  volt READ volt NOTIFY telemetryChanged)
    Q_PROPERTY(double  gas  READ gas  NOTIFY telemetryChanged)
    Q_PROPERTY(double  diffPressure READ diffPressure NOTIFY telemetryChanged)
    Q_PROPERTY(bool    hasData READ hasData NOTIFY telemetryChanged)

    // 数据是否已过期（收到过数据，但超过 staleTimeout 没有再收到）
    //
    // 为什么需要这个而不是只看 hasData / connected：
    //   hasData 表示"曾经收到过"，收到一次就永远为 true。
    //   connected 表示"和 broker 连着"，设备任务卡死、传感器挂了、
    //   设备断电但 TCP 还没超时，这些情况下 connected 依然为 true。
    //   没有这个标志的话，设备停摆时界面还稳稳显示最后一次的数值，
    //   看起来一切正常 —— 工业上位机最忌讳这种"假正常"。
    Q_PROPERTY(bool dataStale READ dataStale NOTIFY dataStaleChanged)

    // —— 历史曲线（三指标）——
    Q_PROPERTY(QVariantList tempHistory READ tempHistory NOTIFY historyChanged)
    Q_PROPERTY(QVariantList humiHistory READ humiHistory NOTIFY historyChanged)
    Q_PROPERTY(QVariantList gasHistory  READ gasHistory  NOTIFY historyChanged)
    Q_PROPERTY(QVariantList diffPressureHistory READ diffPressureHistory NOTIFY historyChanged)
    Q_PROPERTY(int          historyCount READ historyCount NOTIFY historyChanged)

    // —— 阈值（QML 设置，这里负责校验与报警判定）——
    Q_PROPERTY(double tempMin READ tempMin WRITE setTempMin NOTIFY thresholdsChanged)
    Q_PROPERTY(double tempMax READ tempMax WRITE setTempMax NOTIFY thresholdsChanged)
    Q_PROPERTY(double humiMin READ humiMin WRITE setHumiMin NOTIFY thresholdsChanged)
    Q_PROPERTY(double humiMax READ humiMax WRITE setHumiMax NOTIFY thresholdsChanged)
    Q_PROPERTY(double gasMax  READ gasMax  WRITE setGasMax  NOTIFY thresholdsChanged)
    Q_PROPERTY(double diffPressureMin READ diffPressureMin WRITE setDiffPressureMin NOTIFY thresholdsChanged)

    // —— 指令执行状态（点按钮 → 等回执 → 成功 / 失败 / 超时）——
    //
    // 为什么要有这一组状态：
    //   指令是"发出去"就返回的（MQTT publish 不等对端确认），
    //   没有回执的话 UI 只能假设成功。设备没收到、GPIO 驱动失败、
    //   继电器模块接线错，界面表现都一模一样。
    Q_PROPERTY(bool    commandPending READ commandPending NOTIFY commandStateChanged)
    Q_PROPERTY(QString lastAckCmd    READ lastAckCmd    NOTIFY commandStateChanged)
    Q_PROPERTY(bool    lastAckOk     READ lastAckOk     NOTIFY commandStateChanged)
    Q_PROPERTY(QString commandError  READ commandError  NOTIFY commandStateChanged)

public:
    static DeviceModel& getInstance();

    // 和 AppMannager::create 一样的道理：返回的是静态对象，必须声明 CppOwnership。
    // 否则 QQmlEngine 析构时会对静态对象 delete，导致堆损坏（c0000374）崩溃。
    static DeviceModel* create(QQmlEngine *, QJSEngine *) {
        DeviceModel &inst = getInstance();
        QQmlEngine::setObjectOwnership(&inst, QQmlEngine::CppOwnership);
        return &inst;
    }

    QString      deviceStatus() const { return _deviceStatus; }
    double       temp()  const { return _temp; }
    double       humi()  const { return _humi; }
    double       volt()  const { return _volt; }
    double       gas()   const { return _gas; }
    double       diffPressure() const { return _diffPressure; }
    bool         hasData() const { return _hasData; }
    QVariantList tempHistory() const { return _tempHistoryCache; }
    QVariantList humiHistory() const { return _humiHistoryCache; }
    QVariantList gasHistory()  const { return _gasHistoryCache; }
    QVariantList diffPressureHistory() const { return _diffPressureHistoryCache; }
    int          historyCount() const { return _samples.size(); }

    double tempMin() const { return _tempMin; }
    double tempMax() const { return _tempMax; }
    double humiMin() const { return _humiMin; }
    double humiMax() const { return _humiMax; }
    double gasMax()  const { return _gasMax; }
    double diffPressureMin() const { return _diffPressureMin; }

    bool    commandPending() const { return _commandPending; }
    QString lastAckCmd()     const { return _lastAckCmd; }
    bool    lastAckOk()      const { return _lastAckOk; }
    QString commandError()   const { return _commandError; }

    bool    dataStale()      const { return _dataStale; }

    // 数据陈旧阈值（毫秒）。默认 6000：设备 2 秒发一次遥测，留 3 倍余量，
    // 偶发一两包丢失不会误报，真停摆 6 秒内一定报出来。
    // 可注入是为了让测试压到 100ms 级别，不必真等 6 秒。
    void setStaleTimeoutMs(int ms);

    // 指令下发前调用：进入"等待回执"并启动超时计时。
    // 由 AppMannager::setRelay() 等下发入口调用，QML 不需要直接调。
    void beginCommand(const QString &cmd);

    // 超时时长（毫秒）。做成可配置是为了让测试能设成几十毫秒，
    // 不必真的等 3 秒 —— 否则每跑一次测试都要卡住。
    void setCommandTimeoutMs(int ms) { _commandTimeoutMs = ms; }

    void setTempMin(double v);
    void setTempMax(double v);
    void setHumiMin(double v);
    void setHumiMax(double v);
    void setGasMax(double v);
    void setDiffPressureMin(double v);

    // 绑定 MQTT 门面（由 AppMannager 在构造时调用一次）
    void attach(MqttConnection *conn);

signals:
    void deviceStatusChanged();
    void telemetryChanged();
    void historyChanged();
    void thresholdsChanged();
    void commandStateChanged();
    void dataStaleChanged();

    // 报警由 C++ 判定后以信号抛出，QML 只负责 append 到 ListModel
    void alarmRaised(const QString &kind, const QString &text);

public slots:
    // 整体清空（换设备/重连时）
    void reset();

    // 连接成功 → 恢复设备状态显示
    void onConnectivityChanged(bool connected);

    // 阈值校验：任一非法或 min >= max 返回 false，且不写入
    // 参数顺序：温度下限/上限，湿度下限/上限，气体上限，压差下限
    Q_INVOKABLE bool applyThresholds(double tMin, double tMax,
                                      double hMin, double hMax,
                                      double gMax, double dMin);

    // 入口：一条原始报文（由 MqttConnection::rawMessage 直连）
    // 设为 public 是为了让逻辑层验证程序能走完全相同的真实路径，
    // 而不是在旁边复制一份判定公式做对照
    void onRawMessage(const QString &topic, const QString &payload);

private:
    explicit DeviceModel(QObject *parent = nullptr);
    DeviceModel(const DeviceModel &) = delete;
    DeviceModel &operator=(const DeviceModel &) = delete;

    void handleTelemetry(const Message &msg);
    void handleStatus(const Message &msg);
    void handleAck(const Message &msg);
    void onCommandTimeout();
    void checkStale();

    // 阈值持久化（QSettings / ini）。
    //
    // 为什么必须持久化：阈值是"配置"不是"运行时数据"。
    // 不持久化的话上位机每次重启都回到默认值 10/35/20/80，
    // 而设备 NVS 里存的是用户设的值 —— 两边不一致，
    // 界面会拿错误的阈值报警，且用户以为自己设的值还在。
    void loadThresholds();
    void saveThresholds();

    // 单个历史采样点（时间戳 + 三指标）
    struct Sample { qint64 t; double temp; double humi; double gas; double diffPressure; };

    void pushHistory(qint64 tsMs, double temp, double humi, double gas, double diffPressure);
    void rebuildHistoryCache();
    void appendHistoryCache(const Sample &s, bool trimmed);

    // 单通道报警判定（返回 true 表示本次要新报一条）
    bool checkAlarm(const QString &key, double value, double limit,
                    double deadband, bool above);

    // —— 实时值 ——
    QString _deviceStatus = QStringLiteral("-");
    double  _temp = 0.0;
    double  _humi = 0.0;
    double  _volt = 0.0;
    double  _gas  = 0.0;
    double  _diffPressure = 0.0;
    bool    _hasData = false;

    // —— 阈值 ——
    double _tempMin = 10.0;
    double _tempMax = 35.0;
    double _humiMin = 20.0;
    double _humiMax = 80.0;
    double _gasMax  = 50.0;        // MQ-2 报警上限（相对浓度，标定后替换）
    double _diffPressureMin = 2.0; // 微正压下限（Pa），低于此值报隔离失效

    // —— 报警边沿状态：key → 当前是否已处于报警状态 ——
    QHash<QString, bool> _alarmActive;

    // —— 指令回执状态 ——
    bool    _commandPending = false;
    QString _pendingCmd;                  // 正在等待回执的指令名
    QString _lastAckCmd;
    bool    _lastAckOk   = false;
    QString _commandError;
    int     _commandTimeoutMs = 3000;     // MQTT 往返通常 <1s，3s 留足余量
    QTimer *_commandTimer = nullptr;

    // —— 数据陈旧检测 ——
    bool    _dataStale = false;
    qint64  _lastTelemetryMs = 0;         // 最后一次收到遥测的时刻
    int     _staleTimeoutMs = 6000;       // 2 秒一包 × 3 倍余量
    QTimer *_staleTimer = nullptr;        // 周期性检查（不靠定时器算时间差，
                                          // 只负责"到点看一眼"）

    // —— 历史 ——
    QVector<Sample> _samples;
    QVariantList    _tempHistoryCache;
    QVariantList    _humiHistoryCache;
    QVariantList    _gasHistoryCache;
    QVariantList    _diffPressureHistoryCache;
    // 历史长度 1800 点 = 1Hz 下 30 分钟，对应趋势页最长的"30m"档。
    // 原先只有 300 点，导致"30m"实际画出来的内容和"5m"完全一样。
    // 内存占用：每个 Sample 24 字节 × 1800 ≈ 43KB，可以忽略。
    static constexpr int kMaxSamples = 1800;
};

#endif // DEVICEMODEL_H
