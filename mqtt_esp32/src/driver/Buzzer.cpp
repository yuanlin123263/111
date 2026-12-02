#include "driver/Buzzer.h"

#include <Arduino.h>

void Buzzer::writeLevel(bool high)
{
    digitalWrite(_pin, high ? HIGH : LOW);
    _levelOn = high;
}

void Buzzer::begin(int pin)
{
    _pin = pin;

    // 先写锁存器再切输出模式：pinMode(OUTPUT) 的瞬间引脚会先输出一个电平，
    // 顺序反了上电会"啪"一声（继电器那边同一个坑）。
    digitalWrite(_pin, LOW);
    pinMode(_pin, OUTPUT);
    digitalWrite(_pin, LOW);

    _levelOn = false;
    _left    = 0;
    _ready   = true;
}

void Buzzer::beep(uint8_t times, uint16_t onMs, uint16_t offMs)
{
    if (!_ready || times == 0)
        return;

    _onMs  = onMs;
    _offMs = offMs;
    _left  = times;

    // 立刻进入"响"的相位，不等下一次 update
    writeLevel(true);
    _nextMs = millis() + _onMs;
}

void Buzzer::on()
{
    if (!_ready)
        return;
    _left = 0;              // 长响：结束序列，保持电平
    writeLevel(true);
}

void Buzzer::off()
{
    if (!_ready)
        return;
    _left = 0;
    writeLevel(false);
}

void Buzzer::update()
{
    if (!_ready || _left == 0)
        return;

    // 用差值比较而不是 millis() > _nextMs：millis 49.7 天回绕时
    // 直接比较会永久不成立，差值写法天然抗回绕。
    if ((int32_t)(millis() - _nextMs) < 0)
        return;

    if (_levelOn) {
        writeLevel(false);
        --_left;
        if (_left == 0)
            return;                 // 这一轮响完了
        _nextMs = millis() + _offMs;
    } else {
        writeLevel(true);
        _nextMs = millis() + _onMs;
    }
}
