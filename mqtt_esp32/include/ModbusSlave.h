#pragma once
// ============================================================
// 【文件归属】负责人：袁霖
// Modbus RTU 从站封装：把 DeviceController 的状态暴露为 Modbus 寄存器
//
// 设计要点：
//   1. 用 emelianov/modbus-esp8266 库的引用绑定（addCoil/addIreg 绑的是 bool&/uint16_t&），
//      状态自动同步，不用手写双向同步代码。
//   2. mb.task() 必须 ≤1ms 调用一次，否则主站判超时 → 放在 deviceTask 里高频调用。
//   3. 传感器采样不能阻塞 deviceTask → 放独立 sensorTask。
//   4. UART0 留给调试输出，Modbus 用 UART2（GPIO16=RX, GPIO17=TX）。
// ============================================================

#include <ModbusRTU.h>

class DeviceController;

class ModbusSlave {
public:
    static ModbusSlave& instance();

    // 初始化：绑定串口、方向控制引脚、从站地址、寄存器映射
    // dePin: MAX485 的 DE+RE 并接的 GPIO（发送前置高、发完置低）
    void begin(uint8_t slaveAddr = 1, int dePin = 5);

    // 必须在 loop 里高频调用（放 deviceTask）
    void task();

    // 绑定外部状态（DeviceController 的成员引用）
    void bindRelayState(bool& relayOn);
    void bindTelemetry(uint16_t& gas, uint16_t& temp, uint16_t& humi, uint16_t& diffP);
    void bindThresholds(uint16_t& gasHi, uint16_t& tempHi, uint16_t& humiHi, uint16_t& diffPLo);

    // 供外部同步：主站写线圈后，把状态回读到 DeviceController
    bool coilRelay() const { return _coilRelay; }
    void setDiscreteRelay(bool v) { _discreteRelay = v; }

    // 刷新遥测寄存器（sensorTask 或 deviceTask 调用）
    void updateTelemetry(uint16_t gas, uint16_t temp, uint16_t humi, uint16_t diffP);
    void updateAlarmBits(uint16_t bits);

private:
    ModbusSlave() = default;
    ModbusSlave(const ModbusSlave&) = delete;
    ModbusSlave& operator=(const ModbusSlave&) = delete;

    ModbusRTU _mb;
    bool _initialized = false;

    // 寄存器镜像（供 Modbus 库绑定引用）
    bool _coilRelay = false;
    bool _coilAlarmReset = false;
    bool _discreteRelay = false;

    uint16_t _iregGas = 0;
    uint16_t _iregTemp = 0;
    uint16_t _iregHumi = 0;
    uint16_t _iregDiffP = 0;
    uint16_t _iregAlarmBits = 0;

    uint16_t _hregGasHi = 0;
    uint16_t _hregTempHi = 0;
    uint16_t _hregHumiHi = 0;
    uint16_t _hregDiffPLo = 0;
};
