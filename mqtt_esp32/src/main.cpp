#include <Arduino.h>
#include <esp_system.h>
#include "AppManager.h"
#include "proto_schema.h"
#include "driver/Sht3x.h"

// ============================================================
// 【文件归属】负责人：袁霖
// 复位原因 → 可读字符串
//
// 为什么要在启动时打印这个：
//   现象"点开关后灯闪一下"有两种完全不同的成因，靠猜分不清：
//     a) 继电器确实动作了，但状态没保持住（软件问题）
//     b) 板子复位了，begin() 重新把继电器关掉（重启问题）
//   打印复位原因能一句话区分：
//     POWERON(1)  = 正常上电，之前没有复位
//     PANIC(4)    = 程序崩溃（多半是栈溢出 / 空指针）
//     TASK_WDT(6) = 任务卡死被看门狗复位
//     BROWNOUT(9) = 供电电压跌落 —— 继电器吸合瞬间电流冲击导致
//   其中 BROWNOUT 尤其容易误判成"代码 bug"，实际是电源带不动。
// ============================================================
static const char *resetReasonText(esp_reset_reason_t r)
{
    switch (r) {
    case ESP_RST_POWERON:   return "POWERON 正常上电";
    case ESP_RST_EXT:       return "EXT 外部复位引脚";
    case ESP_RST_SW:        return "SW 软件重启(esp_restart)";
    case ESP_RST_PANIC:     return "PANIC 程序崩溃(栈溢出/异常)";
    case ESP_RST_INT_WDT:   return "INT_WDT 中断看门狗";
    case ESP_RST_TASK_WDT:  return "TASK_WDT 任务看门狗";
    case ESP_RST_WDT:       return "WDT 其他看门狗";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP 深睡唤醒";
    case ESP_RST_BROWNOUT:  return "BROWNOUT 供电电压跌落";
    case ESP_RST_SDIO:      return "SDIO 复位";
    default:                return "UNKNOWN";
    }
}
static constexpr int kBuzzerPin = 6;

void buzzerInit() {
    // 先写锁存器再切输出模式：和继电器那边同一个道理，
    // pinMode(OUTPUT) 的瞬间引脚会先输出 LOW/HIGH，
    // 顺序反了上电会"啪"一声。
    digitalWrite(kBuzzerPin, LOW);
    pinMode(kBuzzerPin, OUTPUT);
    digitalWrite(kBuzzerPin, LOW);
}

void buzzerBeep(uint16_t onMs = 200, uint16_t offMs = 800) {
    digitalWrite(kBuzzerPin, HIGH);
    delay(onMs);
    digitalWrite(kBuzzerPin, LOW);
    delay(offMs);
}
void setup() {
    Serial.begin(115200);
    delay(300);

    // 每次启动都打印，点完按钮再看到这一行 = 板子复位了
    Serial.printf("\n===== boot, reset=%s, heap=%u =====\n",
                  resetReasonText(esp_reset_reason()),
                  (unsigned)ESP.getFreeHeap());

    // 注意顺序：先 begin（起 mqttTask 和队列），再 subscribe。
    // subscribe 只是往 subQueue 里丢一条请求，任务已在跑才不会丢。
    // AppManager::instance().begin();
    // AppManager::instance().mqtt().subscribe(proto::kTopicCmd);

    buzzerInit();
    Serial.println("[Buzzer] 自测开始：每 2 秒响 200ms");

    Serial.println("===== setup done =====");
}

void loop() {
   
    static unsigned long lastRead = 0;
    if (millis() - lastRead < 2000) return;
    lastRead = millis();

    // float t = NAN, h = NAN;
    // Sht3x& env = AppManager::instance().device().sensor();
    // if (!env.ready()) {
    //     // 未初始化时 read() 直接返回 false（它不算"读取失败"，
    //     // 所以 failCount 一直是 0，日志会看着像自相矛盾）。
    //     Serial.println("[SHT3x] 未初始化，跳过读取（见启动时的排查提示）");
    //     return;
    // }
    // if (!env.read(t, h)) {
    //     Serial.printf("[SHT3x] 读取失败（累计 %u 次）\n", (unsigned)env.failCount());
    //     return;
    // }
    // Serial.printf("[SHT3x] %.2f C  %.2f %%RH\n", t, h);
    // char buf[160];
    // snprintf(buf, sizeof(buf),
    //          "{\"%s\":\"%s\",\"%s\":%.1f,\"%s\":%.1f,\"%s\":%.1f,\"%s\":%.1f}",
    //          proto::kFieldDeviceId, "esp32",
    //          proto::kFieldGas,      random(0, 500) / 10.0f,   // 0~50.0 模拟气体浓度
    //          proto::kFieldTemp,     t,
    //          proto::kFieldHumi,     h,
    //          proto::kFieldDiffPressure, random(20, 60) / 10.0f);  // 2.0~6.0 Pa 模拟微正压
    // AppManager::instance().mqtt().post(proto::kTopicTelemetry, buf);

    buzzerBeep();
}
