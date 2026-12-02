#ifndef MQTTWORKER_H
#define MQTTWORKER_H

#include <QObject>
#include <QMqttClient>

// ===== 工作线程对象：连接 + 通信（只在这个线程里碰 QMqttClient）=====
// 直接收发原始 JSON（QString），解析放主线程
class MqttWorker : public QObject
{
    Q_OBJECT

public:
    explicit MqttWorker(QObject *parent = nullptr);
    ~MqttWorker() override;

public slots:
    void start(const QString &ip, quint16 port, const QString &clientId);
    void stop();
    void subscribe(const QString &topic);
    void unsubscribe(const QString &topic);
    void sendRaw(const QString &topic, const QString &payload);

signals:
    void connectedChanged(bool connected);
    void rawMessage(const QString &topic, const QString &payload);   // 收到原始 JSON
    void errorOccurred(const QString &err);

private:
    QMqttClient *_client = nullptr;
};

#endif // MQTTWORKER_H
