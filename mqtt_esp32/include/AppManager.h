#pragma once
#include "MqttManager.h"
#include "DeviceController.h"

class AppManager {
public:
    static AppManager& instance();

    MqttManager&       mqtt()   { return _mqtt; }
    DeviceController&  device() { return _device; }

    // 起 mqttTask（连 Wi-Fi + MQTT）和控制任务。
    // 两个任务都在这里创建，main.cpp 不用再操心任务编排。
    void begin() {
        _mqtt.begin();
        _device.begin();
    }

private:
    AppManager() {}
    AppManager(const AppManager&) = delete;
    AppManager(const AppManager&&) = delete;
    AppManager& operator=(const AppManager&) = delete;
    AppManager& operator=(const AppManager&&) = delete;

    MqttManager      _mqtt;
    // 为什么这里持的是引用而不是对象：
    //   DeviceController 的构造函数是 private（单例），但 AppManager 的析构函数
    //   在隐式生成时需要访问它。改成引用 = 不拥有，避免析构时再去碰私有构造。
    DeviceController& _device = DeviceController::instance();
};
