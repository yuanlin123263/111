#include "mqttconnection.h"

MqttConnection::MqttConnection(QObject *parent)
    : QObject(parent)
    , _thread(new QThread(this))
    , _worker(new MqttWorker)      // 不设 parent（要 moveToThread）
{
    _worker->moveToThread(_thread);

    connect(_thread, &QThread::finished, _worker, &QObject::deleteLater);

    // —— worker（工作线程）→ 本对象（主线程）——
    connect(_worker, &MqttWorker::connectedChanged, this, [this](bool c) {
        _connected = c;
        emit connectedChanged();

        // 连上（含重连）→ 自动重订所有已声明的主题
        if (c) {
            for (const QString &t : qAsConst(_subscriptions)) {
                QMetaObject::invokeMethod(_worker, "subscribe", Qt::QueuedConnection,
                                          Q_ARG(QString, t));
            }
        }
    });
    connect(_worker, &MqttWorker::rawMessage, this, &MqttConnection::rawMessage);
    connect(_worker, &MqttWorker::errorOccurred, this, &MqttConnection::errorOccurred);

    _thread->start();
}

MqttConnection::~MqttConnection()
{
    _thread->quit();
    _thread->wait();
}

// —— 主线程 → 工作线程（QueuedConnection 自动跨线程）——
void MqttConnection::connectToHost(const QString &ip, quint16 port, const QString &clientId)
{
    QMetaObject::invokeMethod(_worker, "start", Qt::QueuedConnection,
                              Q_ARG(QString, ip),
                              Q_ARG(quint16, port),
                              Q_ARG(QString, clientId));
}

void MqttConnection::disconnectFromHost()
{
    // 不再用 _connected 守卫：
    // 正在连接中（connecting 状态）时 _connected 还是 false，
    // 原来直接 return 会导致"连到一半想取消"根本取消不了。
    // QMqttClient::disconnectFromHost 在未连接状态调用是安全的空操作。
    QMetaObject::invokeMethod(_worker, "stop", Qt::QueuedConnection);
}

// 声明订阅：记录到列表；已连则立即订，未连则等连上/重连时自动订
void MqttConnection::subscribe(const QString &topic)
{
    if (!_subscriptions.contains(topic))
        _subscriptions.append(topic);

    if (_connected) {
        QMetaObject::invokeMethod(_worker, "subscribe", Qt::QueuedConnection,
                                  Q_ARG(QString, topic));
    }
}

void MqttConnection::unsubscribe(const QString &topic)
{
    _subscriptions.removeAll(topic);

    if (_connected) {
        QMetaObject::invokeMethod(_worker, "unsubscribe", Qt::QueuedConnection,
                                  Q_ARG(QString, topic));
    }
}

void MqttConnection::publish(const QString &topic, const QString &payload)
{
    if (!_connected) {            // 没连上，发不出去
        emit errorOccurred("未连接，无法发送");
        return;
    }
    QMetaObject::invokeMethod(_worker, "sendRaw", Qt::QueuedConnection,
                              Q_ARG(QString, topic),
                              Q_ARG(QString, payload));
}
