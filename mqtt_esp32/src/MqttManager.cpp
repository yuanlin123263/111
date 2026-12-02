#include "MqttManager.h"
#include "AppManager.h"
#include <cstring>

void MqttManager::begin() {
    // 创建队列
    _txQueue  = xQueueCreate(8, sizeof(MqttMessage));   // 待发送
    _rxQueue  = xQueueCreate(8, sizeof(MqttMessage));   // 已接收
    _subQueue = xQueueCreate(8, 64);                    // 订阅请求（主题最多 63 字符）

    _mqtt.setServer(_broker, _port);
    _mqtt.setCallback(&MqttManager::mqttCallback);

    // 只起任务，连接全交给 mqttTask（主线程不阻塞）
    xTaskCreate(mqttTask, "mqtt", 4096, nullptr, 2, nullptr);
}

// —— MQTT 主任务：唯一碰 _mqtt 和 _subscriptions 的地方 ——
void MqttManager::mqttTask(void* param) {
    auto& self = AppManager::instance().mqtt();
    MqttMessage msg;
    char topic[64];

    for (;;) {
        // 保活 / 重连
        if (WiFi.status() != WL_CONNECTED) self.connectWifi();
        if (!self._mqtt.connected()) self.connectMqtt();
        self._mqtt.loop();                 // 触发回调 → 丢 rxQueue

        // 处理"订阅请求"（其他任务丢进来的）
        if (xQueueReceive(self._subQueue, topic, 0) == pdTRUE) {
            bool dup = false;
            for (int i = 0; i < self._subCount; ++i)
                if (strcmp(self._subscriptions[i], topic) == 0) { dup = true; break; }
            if (!dup && self._subCount < MAX_SUBS) {
                strncpy(self._subscriptions[self._subCount], topic, 63);
                self._subscriptions[self._subCount][63] = '\0';
                ++self._subCount;
                if (self._mqtt.connected())
                    self._mqtt.subscribe(topic);        // 已连 → 立即订
            }
        }

        // 取待发消息 → 发送
        if (xQueueReceive(self._txQueue, &msg, 0) == pdTRUE) {
            self._mqtt.publish(msg.topic, msg.payload);
        }

        vTaskDelay(pdMS_TO_TICKS(10));     // 让出 CPU（关键）
    }
}

void MqttManager::connectWifi() {
    if (WiFi.status() == WL_CONNECTED) return;
    Serial.printf("[WiFi] 连接 %s ...\n", _ssid);
    WiFi.mode(WIFI_STA);
    WiFi.begin(_ssid, _password);
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
    }
    Serial.printf("\n[WiFi] 已连接, IP: %s\n", WiFi.localIP().toString().c_str());
}

void MqttManager::connectMqtt() {
    while (!_mqtt.connected()) {
        Serial.print("[MQTT] 连接中...");
        if (_mqtt.connect(_clientId, nullptr, nullptr, "device/esp32/status", 1, true, "offline")) {
            Serial.println("成功");
            _mqtt.publish("device/esp32/status", "online", true);
            // 连上（含重连）→ 订阅所有已声明的主题
            for (int i = 0; i < _subCount; ++i) {
                _mqtt.subscribe(_subscriptions[i]);
                Serial.printf("[MQTT] 订阅: %s\n", _subscriptions[i]);
            }
        } else {
            Serial.printf("失败 rc=%d，2秒后重试\n", _mqtt.state());
            delay(2000);
        }
    }
}

// —— 其他任务调这个声明订阅（只丢队列，线程安全）——
void MqttManager::subscribe(const char* topic) {
    char buf[64];
    strncpy(buf, topic, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    xQueueSend(_subQueue, buf, 0);
}

// —— 其他任务调这个发消息（只碰队列，线程安全）——
bool MqttManager::post(const char* topic, const char* payload) {
    MqttMessage msg;
    strncpy(msg.topic, topic, sizeof(msg.topic) - 1);
    msg.topic[sizeof(msg.topic) - 1] = '\0';
    strncpy(msg.payload, payload, sizeof(msg.payload) - 1);
    msg.payload[sizeof(msg.payload) - 1] = '\0';
    return xQueueSend(_txQueue, &msg, 0) == pdTRUE;
}

// —— 其他任务调这个收消息（线程安全）——
bool MqttManager::receive(MqttMessage& msg, uint32_t timeoutMs) {
    return xQueueReceive(_rxQueue, &msg, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
}

// —— 回调：收到消息 → 丢 rxQueue（由其他任务取用）——
void MqttManager::mqttCallback(char* topic, byte* payload, unsigned int length) {
    auto& self = AppManager::instance().mqtt();
    MqttMessage msg;
    strncpy(msg.topic, topic, sizeof(msg.topic) - 1);
    msg.topic[sizeof(msg.topic) - 1] = '\0';

    unsigned int n = (length < sizeof(msg.payload) - 1) ? length : sizeof(msg.payload) - 1;
    memcpy(msg.payload, payload, n);
    msg.payload[n] = '\0';

    xQueueSend(self._rxQueue, &msg, 0);
}
