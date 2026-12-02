#include "ModbusSlave.h"
#include <Arduino.h>

// 从站地址与硬件引脚
static constexpr uint8_t kSlaveAddr = 1;
static constexpr int     kDePin     = 5;   // MAX485 DE+RE 并接
static constexpr int     kUartNum   = 2;   // UART2: GPIO16=RX, GPIO17=TX

ModbusSlave& ModbusSlave::instance()
{
    static ModbusSlave inst;
    return inst;
}

void ModbusSlave::begin(uint8_t slaveAddr, int dePin)
{
    if (_initialized) return;

    // 方向控制：DE 上电默认拉低（接收态），避免上电时往总线乱发
    pinMode(dePin, OUTPUT);
    digitalWrite(dePin, LOW);

    // 【顺序不能反】必须先把串口开起来，再交给 Modbus 库。
    //
    // 库的 begin() 内部会读 port->baudRate() 去算最小帧间隔：
    //     charSendTime() = 11 * 1000000 / baud      (ModbusRTU.cpp)
    // 若此时 Serial2 还没 begin，baudRate() 返回 0，就是除以零 →
    // Guru Meditation (IntegerDivideByZero)，启动即复位。
    // 踩过的现场是：日志停在 "[SHT3x] 就绪" 之后、
    // "[Modbus] 从站已启动" 之前，看着像传感器把板子搞崩了。
    Serial2.begin(9600, SERIAL_8N1, 16, 17);  // RX=16, TX=17
    _mb.begin(&Serial2, dePin);

    _mb.slave(slaveAddr);

    // ---- 寄存器映射 ----
    // 线圈 Coils (0x)
    _mb.addCoil(0, _coilRelay);       // 继电器输出（读写）
    _mb.addCoil(1, _coilAlarmReset);  // 报警复位（写 1 有效）

    // 离散输入 (1x)
    _mb.addIsts(0, _discreteRelay);   // 继电器实际状态回读

    // 输入寄存器 (3x) — 遥测值
    _mb.addIreg(0, _iregTemp);        // 温度 ×10（int16 补码，253 = 25.3°C）
    _mb.addIreg(1, _iregHumi);        // 湿度 ×10
    _mb.addIreg(2, _iregGas);         // 气体浓度
    _mb.addIreg(3, _iregDiffP);       // 差压 ×10
    _mb.addIreg(4, _iregAlarmBits);   // 报警状态位图

    // 保持寄存器 (4x) — 阈值
    _mb.addHreg(0, _hregTempHi);      // 温度上限 ×10
    _mb.addHreg(1, _hregHumiHi);      // 湿度上限 ×10
    _mb.addHreg(2, _hregGasHi);       // 气体报警阈值
    _mb.addHreg(3, _hregDiffPLo);     // 压差下限

    _initialized = true;
    Serial.printf("[Modbus] 从站已启动，地址=%d，DE=GPIO%d，UART2@9600\n",
                  slaveAddr, dePin);
}

void ModbusSlave::task()
{
    if (!_initialized) return;
    _mb.task();
    yield();  // 让出时间片，避免饿死低优先级任务
}

void ModbusSlave::bindRelayState(bool& relayOn)
{
    // 直接让 _coilRelay 的引用指向外部变量
    // 但 Modbus 库的 addCoil 已经绑了内部 _coilRelay，
    // 所以需要手动同步：在 task() 前后拷贝
    // 简化做法：不绑引用，而是在 task() 前后显式同步
    // 这里先留接口，后续在 deviceTask 里同步
}

void ModbusSlave::bindTelemetry(uint16_t& gas, uint16_t& temp, uint16_t& humi, uint16_t& diffP)
{
    // 同上，留接口
}

void ModbusSlave::bindThresholds(uint16_t& gasHi, uint16_t& tempHi, uint16_t& humiHi, uint16_t& diffPLo)
{
    // 同上，留接口
}

void ModbusSlave::updateTelemetry(uint16_t gas, uint16_t temp, uint16_t humi, uint16_t diffP)
{
    _iregGas  = gas;
    _iregTemp = temp;
    _iregHumi = humi;
    _iregDiffP = diffP;
}

void ModbusSlave::updateAlarmBits(uint16_t bits)
{
    _iregAlarmBits = bits;
}
