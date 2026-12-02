#pragma once
#include <WiFi.h>
#include <PubSubClient.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

// 队列里传递的消息（固定大小，无动态分配）
struct MqttMessage {
    char topic[64];
    char payload[128];
};

class MqttManager {
public:
    void begin();                                            // 连 Wi-Fi + 起 mqttTask
    bool post(const char* topic, const char* payload);       // 丢 txQueue（线程安全，异步发送）
    bool receive(MqttMessage& msg, uint32_t timeoutMs = 0);  // 从 rxQueue 取（线程安全）
    void subscribe(const char* topic);                       // 声明订阅（丢 subQueue，异步、线程安全）

    bool mqttConnected() { return _mqtt.connected(); }

private:
    static void mqttTask(void* param);                       // MQTT 主任务
    static void mqttCallback(char* topic, byte* payload, unsigned int length);
    void connectWifi();
    void connectMqtt();

    // —— Wi-Fi 配置 ——
    const char* _ssid     = "339";
    const char* _password = "339339123";

    // —— MQTT 配置 ——
    const char* _broker   = "192.168.1.13";
    uint16_t    _port     = 1883;
    const char* _clientId = "esp32_client_01";

    WiFiClient   _wifi;
    PubSubClient _mqtt{_wifi};

    QueueHandle_t _txQueue  = nullptr;   // 待发送（其他任务 → mqttTask）
    QueueHandle_t _rxQueue  = nullptr;   // 已接收（mqttTask → 其他任务）
    QueueHandle_t _subQueue = nullptr;   // 订阅请求（其他任务 → mqttTask）

    // 订阅列表（连上/重连后自动订；只有 mqttTask 访问，无需锁）
    static const int MAX_SUBS = 8;
    char _subscriptions[MAX_SUBS][64];
    int  _subCount = 0;
};
