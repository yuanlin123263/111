#include "devicemodel.h"
#include "mqttconnection.h"
#include "Code.h"

#include <QDateTime>
#include <QMetaObject>
#include <QSettings>
#include <QTimer>
#include <cmath>

// QSettings 的键名。集中在这里，避免 load 和 save 各写一份字面量写歪。
// 用 IniFormat 而不是 Windows 注册表：出问题时能直接打开文件看，
// 现场排查比翻注册表快得多。
static constexpr const char *kKeyTempMin = "thresholds/tempMin";
static constexpr const char *kKeyTempMax = "thresholds/tempMax";
static constexpr const char *kKeyHumiMin = "thresholds/humiMin";
static constexpr const char *kKeyHumiMax = "thresholds/humiMax";
static constexpr const char *kKeyGasMax  = "thresholds/gasMax";
static constexpr const char *kKeyDiffPMin = "thresholds/diffPressureMin";

// 显式指定组织名/应用名，不依赖 QCoreApplication 的全局设置：
// 单例可能在 main() 设置之前就构造，靠全局值容易拿到空组织名。
static QSettings makeSettings()
{
    return QSettings(QSettings::IniFormat, QSettings::UserScope,
                     QStringLiteral("mqttTest"), QStringLiteral("mqttTest"));
}

// 一对阈值是否可用。配置文件是纯文本，用户可能手改坏。
static bool validPair(double lo, double hi)
{
    return !std::isnan(lo) && !std::isnan(hi) && lo < hi;
}

// 报警死区：数值回落到离阈值这么远才算恢复正常，避免在阈值附近抖动反复报警
static constexpr double kTempDeadband = 1.0;   // °C
static constexpr double kHumiDeadband = 3.0;   // %

// 本机负责的设备 ID，对应 topic 的第二段：device/{id}/...
// 现在只有一台设备，将来多设备时这里换成设备列表即可
static constexpr const char *kDeviceId = "esp32";

DeviceModel &DeviceModel::getInstance()
{
    static DeviceModel instance;
    return instance;
}

DeviceModel::DeviceModel(QObject *parent)
    : QObject(parent)
{
    // 指令回执超时计时器。singleShot：每条指令重新计时，不累积。
    _commandTimer = new QTimer(this);
    _commandTimer->setSingleShot(true);
    connect(_commandTimer, &QTimer::timeout, this, &DeviceModel::onCommandTimeout);

    // 数据陈旧检查：周期性"看一眼"，而不是用一次性定时器。
    // 用一次性定时器需要在每包遥测里重启它，1Hz 下每秒重启动一次，
    // 既不必要又容易在重连时漏掉。
    //
    // 检查间隔取阈值的 1/4 并夹在 20ms~1000ms：
    //   默认 6000ms → 1000ms 检查一次，最坏 7 秒发现停摆，够用且不费 CPU
    //   测试注入 100ms → 25ms 检查一次，几百毫秒内就能断言
    _staleTimer = new QTimer(this);
    connect(_staleTimer, &QTimer::timeout, this, &DeviceModel::checkStale);
    _staleTimer->start(qBound(20, _staleTimeoutMs / 4, 1000));

    // 恢复上次保存的阈值。放在最后：前面两个定时器已经就绪，
    // 即使阈值恢复失败也不影响陈旧检测。
    loadThresholds();
}

void DeviceModel::loadThresholds()
{
    QSettings s = makeSettings();

    const double tMin = s.value(kKeyTempMin, _tempMin).toDouble();
    const double tMax = s.value(kKeyTempMax, _tempMax).toDouble();
    const double hMin = s.value(kKeyHumiMin, _humiMin).toDouble();
    const double hMax = s.value(kKeyHumiMax, _humiMax).toDouble();
    const double gMax = s.value(kKeyGasMax,  _gasMax).toDouble();
    const double dMin = s.value(kKeyDiffPMin, _diffPressureMin).toDouble();

    if (!validPair(tMin, tMax) || !validPair(hMin, hMax) || std::isnan(gMax) || std::isnan(dMin)) {
        qWarning("阈值配置非法，已回退默认值");
        return;
    }

    _tempMin = tMin; _tempMax = tMax;
    _humiMin = hMin; _humiMax = hMax;
    _gasMax  = gMax;
    _diffPressureMin = dMin;
}

void DeviceModel::saveThresholds()
{
    QSettings s = makeSettings();
    s.setValue(kKeyTempMin, _tempMin);
    s.setValue(kKeyTempMax, _tempMax);
    s.setValue(kKeyHumiMin, _humiMin);
    s.setValue(kKeyHumiMax, _humiMax);
    s.setValue(kKeyGasMax,  _gasMax);
    s.setValue(kKeyDiffPMin, _diffPressureMin);
}

void DeviceModel::attach(MqttConnection *conn)
{
    if (!conn)
        return;

    // 同一线程内的直连，自动排队，无需显式指定连接类型
    connect(conn, &MqttConnection::rawMessage,
            this, &DeviceModel::onRawMessage);
    connect(conn, &MqttConnection::connectedChanged,
            this, [this, conn] { onConnectivityChanged(conn->isConnected()); });
}

void DeviceModel::onRawMessage(const QString &topic, const QString &payload)
{
    // 用 topic 精确后缀匹配而不是 indexOf("status")：
    // 后者会把 device/esp32/statusx 之类的主题也误判成状态主题
    const QStringList parts = topic.split(QLatin1Char('/'));
    const QString purpose = parts.isEmpty() ? QString() : parts.last();

    // 主题格式：{产品前缀}/{deviceId}/{方向}/{用途}
    // 只处理本设备（deviceId 段匹配）的报文，避免接错设备的数据串进来
    if (parts.size() < 3 || parts.at(1) != QLatin1String(kDeviceId))
        return;

    if (purpose == QLatin1String("status")) {
        // status 主题承载两种格式，必须按内容区分：
        //   1. 裸字符串 online / offline —— 上线通知 + LWT 遗嘱（retain）
        //   2. JSON 回执 {"cmd":"setRelay","ok":true,"relay":1}
        //      下位机 DeviceController::reportAck() 就是发到这个主题
        //
        // 原来这里无条件当成裸字符串，导致回执 JSON 被写进 _deviceStatus，
        // 界面上"设备状态"会显示成一整串 JSON，同时回执里的 ok 被完全丢弃。
        //
        // 用首字符 '{' 判断而不是"先试 JSON 解析、失败再当字符串"：
        // 后者对每条 online/offline 都要白跑一次解析，且失败信息会刷日志。
        const QString trimmed = payload.trimmed();
        if (trimmed.startsWith(QLatin1Char('{'))) {
            Code code;
            if (code.decode(trimmed.toUtf8()))
                handleAck(code.message());
            return;
        }

        Message msg;
        msg.status = trimmed;
        handleStatus(msg);
        return;
    }

    if (purpose != QLatin1String("telemetry"))
        return;

    Code code;
    if (!code.decode(payload.toUtf8()))
        return;                       // 非法 JSON 直接丢弃，不再 console.log 刷屏

    handleTelemetry(code.message());
}

void DeviceModel::handleStatus(const Message &msg)
{
    if (msg.status.isEmpty())
        return;

    if (_deviceStatus != msg.status) {
        _deviceStatus = msg.status;
        emit deviceStatusChanged();
    }
}

void DeviceModel::beginCommand(const QString &cmd)
{
    _pendingCmd     = cmd;
    _commandPending = true;
    _commandError.clear();
    _lastAckOk      = false;

    // 每条新指令重新计时：上一条的超时不能误判到这一条上
    if (_commandTimer)
        _commandTimer->start(_commandTimeoutMs);

    emit commandStateChanged();
}

void DeviceModel::handleAck(const Message &msg)
{
    if (!msg.hasOk)
        return;                 // 不是回执报文（例如误发的 JSON 遥测）

    _lastAckCmd = msg.cmd;
    _lastAckOk  = msg.ok;

    // 只有"回执的指令名与正在等待的一致"时才清除 pending。
    // 否则一条迟到的旧回执会把当前这条指令误判成已完成 ——
    // 现场表现是"点了没反应但按钮自己恢复了"。
    const bool matches = msg.cmd.isEmpty() || msg.cmd == _pendingCmd;
    if (_commandPending && matches) {
        _commandPending = false;
        _commandError.clear();
        if (_commandTimer)
            _commandTimer->stop();
    }

    emit commandStateChanged();
}

void DeviceModel::onCommandTimeout()
{
    if (!_commandPending)
        return;

    _commandPending = false;
    _commandError = QStringLiteral("设备未响应（%1 秒超时）")
                        .arg(_commandTimeoutMs / 1000.0, 0, 'g', 2);
    emit commandStateChanged();
}

void DeviceModel::setStaleTimeoutMs(int ms)
{
    if (ms <= 0)
        return;
    _staleTimeoutMs = ms;

    // 间隔跟着阈值一起调整，否则注入 100ms 阈值但间隔还是 1 秒，测试就测不出来
    if (_staleTimer)
        _staleTimer->start(qBound(20, _staleTimeoutMs / 4, 1000));
}

void DeviceModel::checkStale()
{
    // 从来没收到过数据时不算"过期"：
    // 那是"还没连上"，由 deviceStatus / connected 表达，
    // 这里再报一次会让 UI 同时出现两条不同措辞的提示。
    if (!_hasData || _lastTelemetryMs == 0)
        return;

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const bool stale = (now - _lastTelemetryMs) > _staleTimeoutMs;

    if (stale != _dataStale) {
        _dataStale = stale;
        emit dataStaleChanged();
    }
}

void DeviceModel::handleTelemetry(const Message &msg)
{
    _hasData = true;

    // 记下到达时刻：数据陈旧检测的唯一依据。
    // 用 currentMSecsSinceEpoch 而不是单调时钟，是因为要和历史点的
    // 时间戳口径一致；这里只做差值比较，不受系统时间跳变影响。
    _lastTelemetryMs = QDateTime::currentMSecsSinceEpoch();

    // 收到新数据立刻解除"陈旧"状态，不必等下一次定时检查 ——
    // 否则设备恢复后界面上还要多挂最多 1 秒的"数据过期"。
    if (_dataStale) {
        _dataStale = false;
        emit dataStaleChanged();
    }

    // 单位：温度可能带小数，湿度/电压同理，原样保留精度由 QML 决定显示位数
    if (msg.hasTemp) _temp = msg.temp;
    if (msg.hasHumi) _humi = msg.humi;
    if (msg.hasVolt) _volt = msg.volt;
    if (msg.hasGas)  _gas  = msg.gas;
    if (msg.hasDiffPressure) _diffPressure = msg.diffPressure;

    emit telemetryChanged();

    // —— 报警：边沿触发，只有"从正常变超限"才抛一次 ——
    static constexpr double kGasDeadband = 2.0;   // 气体浓度死区
    static constexpr double kDiffPDeadband = 0.5; // 压差死区

    if (msg.hasTemp) {
        const bool high = _temp > _tempMax;
        const bool low  = _temp < _tempMin;
        if (high && checkAlarm(QStringLiteral("temp_high"), _temp, _tempMax, kTempDeadband, true))
            emit alarmRaised(QStringLiteral("temp"), QStringLiteral("温度过高: %1 °C").arg(_temp, 0, 'f', 1));
        if (low && checkAlarm(QStringLiteral("temp_low"), _temp, _tempMin, kTempDeadband, false))
            emit alarmRaised(QStringLiteral("temp"), QStringLiteral("温度过低: %1 °C").arg(_temp, 0, 'f', 1));
        if (!high && !low) {
            checkAlarm(QStringLiteral("temp_high"), _temp, _tempMax, kTempDeadband, true);
            checkAlarm(QStringLiteral("temp_low"),  _temp, _tempMin, kTempDeadband, false);
        }
    }

    if (msg.hasHumi) {
        const bool high = _humi > _humiMax;
        const bool low  = _humi < _humiMin;
        if (high && checkAlarm(QStringLiteral("humi_high"), _humi, _humiMax, kHumiDeadband, true))
            emit alarmRaised(QStringLiteral("humi"), QStringLiteral("湿度过高: %1 %").arg(_humi, 0, 'f', 1));
        if (low && checkAlarm(QStringLiteral("humi_low"), _humi, _humiMin, kHumiDeadband, false))
            emit alarmRaised(QStringLiteral("humi"), QStringLiteral("湿度过低: %1 %").arg(_humi, 0, 'f', 1));
        if (!high && !low) {
            checkAlarm(QStringLiteral("humi_high"), _humi, _humiMax, kHumiDeadband, true);
            checkAlarm(QStringLiteral("humi_low"),  _humi, _humiMin, kHumiDeadband, false);
        }
    }

    if (msg.hasGas) {
        const bool high = _gas > _gasMax;
        if (high && checkAlarm(QStringLiteral("gas_high"), _gas, _gasMax, kGasDeadband, true))
            emit alarmRaised(QStringLiteral("gas"), QStringLiteral("可燃气体超限: %1").arg(_gas, 0, 'f', 1));
        if (!high)
            checkAlarm(QStringLiteral("gas_high"), _gas, _gasMax, kGasDeadband, true);
    }

    if (msg.hasDiffPressure) {
        const bool low = _diffPressure < _diffPressureMin;
        if (low && checkAlarm(QStringLiteral("diffP_low"), _diffPressure, _diffPressureMin, kDiffPDeadband, false))
            emit alarmRaised(QStringLiteral("diffP"), QStringLiteral("微正压不足: %1 Pa").arg(_diffPressure, 0, 'f', 2));
        if (!low)
            checkAlarm(QStringLiteral("diffP_low"), _diffPressure, _diffPressureMin, kDiffPDeadband, false);
    }

    pushHistory(msg.ts,
                msg.hasTemp ? msg.temp : _temp,
                msg.hasHumi ? msg.humi : _humi,
                msg.hasGas  ? msg.gas  : _gas,
                msg.hasDiffPressure ? msg.diffPressure : _diffPressure);
}

// 返回值 = "本次是否应当新产生一条报警"
// 同一 key 已处于报警态时返回 false；只有越过死区回落到正常才清除报警态，
// 这样数值在阈值附近抖动时不会反复报。
// above = true 表示"超过上限"，false 表示"低于下限"。
bool DeviceModel::checkAlarm(const QString &key, double value, double limit,
                             double deadband, bool above)
{
    // 越界判断把死区算进去：报警后必须退回到 limit ∓ deadband 才算恢复
    const bool active = _alarmActive.value(key, false);
    const bool over   = above ? (value > limit) : (value < limit);

    if (active) {
        // 已经在报警：只有明显回到安全区才复位
        const bool safe = above ? (value < limit - deadband)
                                : (value > limit + deadband);
        if (safe)
            _alarmActive[key] = false;
        return false;
    }

    if (!over)
        return false;

    _alarmActive[key] = true;
    return true;
}

void DeviceModel::pushHistory(qint64 tsMs, double temp, double humi, double gas, double diffPressure)
{
    const qint64 t = tsMs > 0 ? tsMs : QDateTime::currentMSecsSinceEpoch();
    const Sample s{ t, temp, humi, gas, diffPressure };
    _samples.append(s);

    bool trimmed = false;
    if (_samples.size() > kMaxSamples) {
        const int drop = _samples.size() - kMaxSamples;
        _samples.remove(0, drop);
        trimmed = true;
    }

    appendHistoryCache(s, trimmed);
    emit historyChanged();
}

void DeviceModel::rebuildHistoryCache()
{
    _tempHistoryCache.clear();
    _humiHistoryCache.clear();
    _gasHistoryCache.clear();
    _diffPressureHistoryCache.clear();
    _tempHistoryCache.reserve(_samples.size());
    _humiHistoryCache.reserve(_samples.size());
    _gasHistoryCache.reserve(_samples.size());
    _diffPressureHistoryCache.reserve(_samples.size());

    for (const Sample &s : qAsConst(_samples)) {
        _tempHistoryCache.append(s.temp);
        _humiHistoryCache.append(s.humi);
        _gasHistoryCache.append(s.gas);
        _diffPressureHistoryCache.append(s.diffPressure);
    }
}

// 增量追加：正常情况下每个采样点只 append 元素，
// 避免每次收到数据都把 1800 个点完整重建一遍。
// 只有在发生环形裁剪时才整体重建。
void DeviceModel::appendHistoryCache(const Sample &s, bool trimmed)
{
    if (trimmed) {
        rebuildHistoryCache();
        return;
    }
    _tempHistoryCache.append(s.temp);
    _humiHistoryCache.append(s.humi);
    _gasHistoryCache.append(s.gas);
    _diffPressureHistoryCache.append(s.diffPressure);
}

void DeviceModel::reset()
{
    _temp = 0.0;
    _humi = 0.0;
    _volt = 0.0;
    _gas  = 0.0;
    _diffPressure = 0.0;
    _hasData = false;
    _deviceStatus = QStringLiteral("-");
    _samples.clear();
    _alarmActive.clear();

    // 指令回执状态一并清掉：换设备/重连时旧的 pending 和错误信息都失效了
    _commandPending = false;
    _pendingCmd.clear();
    _lastAckCmd.clear();
    _lastAckOk = false;
    _commandError.clear();
    if (_commandTimer)
        _commandTimer->stop();

    // 陈旧状态复位：清空后 hasData 为 false，checkStale 会直接返回，
    // 不会在"刚重置还没收到数据"的窗口里误报过期
    _dataStale = false;
    _lastTelemetryMs = 0;

    rebuildHistoryCache();

    emit telemetryChanged();
    emit deviceStatusChanged();
    emit historyChanged();
    emit commandStateChanged();
    emit dataStaleChanged();
}

void DeviceModel::onConnectivityChanged(bool connected)
{
    if (!connected) {
        // 断线后设备状态显示不可信，标记为离线
        // 注意：不清历史，断线重连后曲线应继续保持连续
        if (_deviceStatus != QLatin1String("offline")) {
            _deviceStatus = QStringLiteral("offline");
            emit deviceStatusChanged();
        }
        // 报警态复位：断线期间无法判定，重连后重新走边沿触发
        _alarmActive.clear();
    }
}

// —— 阈值 ——

void DeviceModel::setTempMin(double v)
{
    if (qFuzzyCompare(_tempMin, v)) return;
    _tempMin = v;
    emit thresholdsChanged();
}

void DeviceModel::setTempMax(double v)
{
    if (qFuzzyCompare(_tempMax, v)) return;
    _tempMax = v;
    emit thresholdsChanged();
}

void DeviceModel::setHumiMin(double v)
{
    if (qFuzzyCompare(_humiMin, v)) return;
    _humiMin = v;
    emit thresholdsChanged();
}

void DeviceModel::setHumiMax(double v)
{
    if (qFuzzyCompare(_humiMax, v)) return;
    _humiMax = v;
    emit thresholdsChanged();
}

void DeviceModel::setGasMax(double v)
{
    if (qFuzzyCompare(_gasMax, v)) return;
    _gasMax = v;
    emit thresholdsChanged();
}

void DeviceModel::setDiffPressureMin(double v)
{
    if (qFuzzyCompare(_diffPressureMin, v)) return;
    _diffPressureMin = v;
    emit thresholdsChanged();
}

// QML 侧一次性提交六个值：要么全成功，要么一个都不改
bool DeviceModel::applyThresholds(double tMin, double tMax,
                                  double hMin, double hMax,
                                  double gMax, double dMin)
{
    if (std::isnan(tMin) || std::isnan(tMax) || std::isnan(hMin) || std::isnan(hMax)
        || std::isnan(gMax) || std::isnan(dMin))
        return false;
    if (tMin >= tMax || hMin >= hMax || gMax <= 0 || dMin <= 0)
        return false;

    setTempMin(tMin); setTempMax(tMax);
    setHumiMin(hMin); setHumiMax(hMax);
    setGasMax(gMax);
    setDiffPressureMin(dMin);

    saveThresholds();
    return true;
}
