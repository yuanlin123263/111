#ifndef MQTTCONNECTION_H
#define MQTTCONNECTION_H

#include <QObject>
#include <QThread>
#include <QStringList>
#include <QQmlEngine>
#include "MqttWorker.h"

// ===== 门面（主线程）：管理 QThread + MqttWorker，转发信号/方法 =====
// 真正的 QMqttClient 在 MqttWorker（工作线程）里
class MqttConnection : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool connected READ isConnected NOTIFY connectedChanged)

public:
    explicit MqttConnection(QObject *parent = nullptr);
    ~MqttConnection() override;

    bool isConnected() const { return _connected; }

public slots:
    // 主线程调用 → 转到工作线程执行
    void connectToHost(const QString &ip, quint16 port, const QString &clientId);
    void disconnectFromHost();
    void subscribe(const QString &topic);
    void unsubscribe(const QString &topic);
    void publish(const QString &topic, const QString &payload);

signals:
    void connectedChanged();
    void rawMessage(const QString &topic, const QString &payload);   // 工作线程转发
    void errorOccurred(const QString &err);

private:
    QThread    *_thread = nullptr;
    MqttWorker *_worker = nullptr;
    bool        _connected = false;

    QStringList _subscriptions;   // 已声明的订阅（连上/重连后自动重订）
};

#endif // MQTTCONNECTION_H
