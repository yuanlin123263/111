#include "MqttWorker.h"

MqttWorker::MqttWorker(QObject *parent)
    : QObject(parent)
{
    // 注意：不在这里创建 QMqttClient！
    // QMqttClient 内部的 QSocketNotifier 会绑定"创建它的线程"，
    // 如果主线程创建再 moveToThread，QSocketNotifier 线程不匹配 → 报错：
    // "QSocketNotifier: Socket notifiers cannot be enabled or disabled from a different thread"
    // 所以放到 start()（工作线程）里创建。
}

MqttWorker::~MqttWorker() {}

void MqttWorker::start(const QString &ip, quint16 port, const QString &clientId)
{
    // 第一次连接时，在工作线程创建 QMqttClient
    if (!_client) {
        _client = new QMqttClient(this);

        connect(_client, &QMqttClient::connected, this, [this] {
            emit connectedChanged(true);
        });
        connect(_client, &QMqttClient::disconnected, this, [this] {
            emit connectedChanged(false);
        });
        connect(_client, &QMqttClient::messageReceived, this,
                [this](const QByteArray &payload, const QMqttTopicName &topic) {
            emit rawMessage(topic.name(), QString::fromUtf8(payload));
        });
        connect(_client, &QMqttClient::errorChanged, this,
                [this](QMqttClient::ClientError e) {
            // NoError 是"错误已清除"的通知（例如重连成功），不该报给用户
            if (e == QMqttClient::NoError)
                return;
            emit errorOccurred(QString("MQTT 错误: %1").arg(int(e)));
        });
    }

    _client->setHostname(ip);
    _client->setPort(port);
    _client->setClientId(clientId);
    _client->connectToHost();
}

void MqttWorker::stop()
{
    if (_client)
        _client->disconnectFromHost();
}

void MqttWorker::subscribe(const QString &topic)
{
    if (_client)
        _client->subscribe(QMqttTopicFilter(topic));
}

void MqttWorker::unsubscribe(const QString &topic)
{
    if (_client)
        _client->unsubscribe(QMqttTopicFilter(topic));
}

void MqttWorker::sendRaw(const QString &topic, const QString &payload)
{
    if (_client)
        _client->publish(QMqttTopicName(topic), payload.toUtf8());
}
