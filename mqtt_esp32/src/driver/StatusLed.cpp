#include "driver/StatusLed.h"

#include <Arduino.h>

void StatusLed::begin()
{
    if (_ready)
        return;

    _strip.begin();
    _strip.setBrightness(kBrightness);
    _strip.clear();
    _strip.show();      // 不 show 的话 LED 会保持上一次的随机状态
    _ready = true;

    Serial.printf("[Led] 板载 WS2812 初始化完成，GPIO%d\n", kPin);
}

void StatusLed::probeCandidates()
{
    struct Candidate {
        int     pin;
        uint8_t r, g, b;
        const char *color;
    };

    // 三种常见的克隆板接法。顺序按概率排，48 是官方 DevKitC-1 的接法。
    static const Candidate kCandidates[] = {
        { 48, 255,   0,   0, "红" },
        { 38,   0, 255,   0, "绿" },
        { 47,   0,   0, 255, "蓝" },
    };

    Serial.println("[Led] 开始探测板载 RGB 引脚，看实际亮什么颜色：");

    for (const auto &c : kCandidates) {
        // 局部对象：离开作用域自动析构，不会累积像素缓冲
        Adafruit_NeoPixel probe(1, c.pin, NEO_GRB + NEO_KHZ800);
        probe.begin();
        probe.setBrightness(80);          // 探测时亮一点，方便看清
        probe.setPixelColor(0, probe.Color(c.r, c.g, c.b));
        probe.show();

        Serial.printf("[Led]   正在试 GPIO%d（%s）...\n", c.pin, c.color);
        delay(1200);

        probe.clear();
        probe.show();
        delay(200);
    }

    Serial.println("[Led] 探测结束。亮红=48  亮绿=38  亮蓝=47，"
                   "把对应的数字填到 StatusLed::kPin");
}

void StatusLed::setColor(uint8_t r, uint8_t g, uint8_t b)
{
    if (!_ready)
        begin();

    _strip.setPixelColor(0, _strip.Color(r, g, b));
    _strip.show();
}

void StatusLed::off()
{
    setColor(0, 0, 0);
}
