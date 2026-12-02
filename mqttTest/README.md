# ESP32 工业环境监测系统

Qt6 上位机 + ESP32-S3 下位机，MQTT 双向通信，含完整测试体系。

- **上位机** `E:\qtrumen\QT\mqttTest`：Qt 6.5.3 / Qt Quick / QMqtt / MinGW 64-bit
- **下位机** `E:\esp\Project\mqtt_esp32`：ESP32-S3-DevKitC-1 N16R8 / Arduino core 2.0.17 / PlatformIO

---

## 一、系统架构

```
┌─────────────────────── 上位机（Qt6）───────────────────────┐
│                                                            │
│  AppMannager (QML_SINGLETON)   全局门面 + topic 常量        │
│   ├─ MqttConnection            管 QThread                  │
│   │    └─ QThread → MqttWorker    QMqttClient 只在此线程    │
│   └─ attach() → DeviceModel (QML_SINGLETON)  数据中枢       │
│         └─ Code (JSON ⇄ Message)                          │
│                                                            │
│  QML 层：Main.qml + MonitorPage / TrendPage / AlarmPage /  │
│          SettingsPage（纯展示，数据由 property 注入）        │
└────────────────────────────────────────────────────────────┘
                            ↕ MQTT（局域网 broker）
┌─────────────────────── 下位机（ESP32）─────────────────────┐
│                                                            │
│  AppManager (单例)                                         │
│   ├─ MqttManager        mqttTask（优先级 2）               │
│   │     _txQueue / _rxQueue / _subQueue（深度 8，POD）      │
│   └─ DeviceController   deviceTask（优先级 3）             │
│         └─ cmd::parse()  JSON → DeviceCommand              │
│              ├─ StatusLed   板载 WS2812（GPIO48）          │
│              └─ writeRelayPin → 继电器（GPIO4）             │
└────────────────────────────────────────────────────────────┘
```

**分层的核心约束**：MQTT 层只搬字节，不解析业务；解析和驱动都在业务层。
下位机 `mqttTask` 不知道 JSON 长什么样，上位机 `MqttWorker` 不知道报文语义。

---

## 二、通信协议

### Topic

| Topic | 方向 | 内容 |
|---|---|---|
| `device/esp32/telemetry` | 设备 → 上位机 | JSON 遥测 |
| `device/esp32/status` | 设备 → 上位机 | 裸字符串 `online`/`offline`（retain）+ JSON 回执 |
| `device/esp32/cmd` | 上位机 → 设备 | JSON 指令 |

### 报文

**遥测**（只输出实际存在的字段）

```json
{"deviceId":"esp32","ts":1730000000000,"temp":25.5,"humi":60,"volt":3.3}
```

**指令**

```json
{"cmd":"setRelay","relay":1}
{"cmd":"setRgb","r":255,"g":0,"b":0}
{"cmd":"setThreshold","channel":0,"lo":10,"hi":35}
{"cmd":"queryStatus"}
```

**回执**（发到 status topic）

```json
{"cmd":"setRelay","ok":true,"relay":1}
{"cmd":"setThreshold","ok":false}
```

### 两端如何保持一致

**只共享字段名常量，不共享结构体**（`include/proto_schema.h`，纯 `constexpr const char*`）。

理由：

1. 上位机侧是 `QString`，下位机侧只能是 `char*`，类型天然对不上
2. 下位机队列是 FreeRTOS 队列，**按位拷贝**，含 `std::string` 的结构体会导致野指针
3. 结构体各写一份，字段类型不一致时编译器不报错，只会悄悄错位；
   而字符串常量错一个字母就是通信直接失败，问题立刻暴露

---

## 三、关键设计决策

### 上位机

**QML 单例的 `create()` 必须声明 `CppOwnership`**

工厂返回的是函数内静态对象的地址，引擎默认视为自己所有，析构时会对静态对象
`delete`，导致堆损坏 `c0000374`。症状是点窗口叉号直接崩溃。

```cpp
static Xxx* create(QQmlEngine*, QJSEngine*) {
    static Xxx inst;
    QQmlEngine::setObjectOwnership(&inst, QQmlEngine::CppOwnership);
    return &inst;
}
```

**报警用 C++ 边沿触发 + 死区，不在 QML 逐条比较**

单纯比较阈值会导致超限期间每条遥测都产生一条报警（1Hz 下 1 小时 3600 条）。
现在只在"从正常变超限"时产生一次，回落到 `阈值 - 死区`（温度 1°C / 湿度 3%）
才复位，防止数值在阈值附近抖动时反复报警。

**历史曲线用 `QVector` + 环形裁剪，上限 1800 点**

1800 点 = 1Hz 下 30 分钟，对应趋势页最长档。**缓冲容量必须 ≥ 最长档的点数**，
否则长档和短档会画出同一段数据（曾出现 5m/30m 都是 300 点的情况）。

**`encode()` 只输出有值的字段**

遥测用 `hasTemp/hasHumi/hasVolt`，指令参数用 `hasRelay/hasRgb/hasThreshold`。
不这么做的话下行指令会带 `{"deviceId":"","ts":0,"relay":0}` 这类噪声，
设备端还得多判断"这条到底是不是 setRelay"。

**`status` topic 承载两种格式，按首字符区分**

裸字符串 `online`/`offline`（上线通知 + LWT 遗嘱）和 JSON 回执混在同一 topic。
`onRawMessage()` 用 `payload.trimmed().startsWith('{')` 判断。
不区分的话回执 JSON 会被写进 `deviceStatus`，界面上显示成一整串 JSON。

**指令回执状态机**

MQTT `publish()` 返回只表示"塞进发送缓冲"，不代表设备收到、更不代表执行成功。
`DeviceModel` 维护 `commandPending` / `lastAckOk` / `commandError`，
超时 3 秒未收到回执则报"设备未响应"。

`beginCommand()` **必须在 `publish()` 之前调用**：本地 broker 延迟极低时，
设备可能在 `publish()` 返回前就回了回执。顺序反了会出现"回执先到、pending 后置"，
按钮永远停在等待态。这个 bug 有个恶劣特征——**网络越快越容易触发**。

**数据陈旧检测 `dataStale`**

`hasData` 只表示"曾经收到过"，收到一次就永远为 `true`；`connected` 只表示
和 broker 连着。设备任务卡死、传感器挂了、断电但 TCP 未超时，这两种都为真。
没有 `dataStale` 的话，设备停摆时界面还稳稳显示最后一次的数值——工业上位机
最忌讳的"假正常"。

界面三态：**黄 = 数据过期、绿 = 在线、红 = 离线**。过期不能用红色，
"在线但不更新"和"真的离线"排查方向完全不同。

### 下位机

**队列只传 POD，业务类型永不进队列**

`MqttMessage{char topic[64]; char payload[128];}` 是纯 POD。
FreeRTOS 队列按位拷贝，`std::string` / `std::variant` 这类非平凡类型进去就是野指针。

**`rxQueue` 消费权归 `DeviceController` 独占**

队列是竞争消费，`loop()` 里若再调一次 `receive()`，指令会被随机抢走，
表现为"偶尔点继电器没反应"。

**用扁平 `DeviceCommand`，不用 `std::any` / `std::variant` / 自定义字节容器**

- `std::any`：超过 `sizeof(void*)` 必堆分配；取错类型抛异常
- `std::variant`：全 POD 成员也不是 trivially copyable，队列按位拷贝不可靠
- `RawCommand{type, len, data[16]}`：`len` 与 `data` 无强制同步，易越界

最终是 8 字节的 `enum + 字段` 结构，加指令就加字段。
到指令种类超过 8 种且参数完全互不相关时再考虑换，现在换是给不存在的需求做设计。

**继电器极性集中到一处**

```cpp
static constexpr bool kRelayActiveLow = false;   // 换模块只改这一行
constexpr bool levelFor(bool logicalOn, bool activeLow) {
    return activeLow ? !logicalOn : logicalOn;
}
```

业务代码永远传逻辑值，不直接写 `HIGH`/`LOW`。漏改一处的后果是某个动作
和别的动作反向——现场表现为"开灯有时灵有时不灵"，极难定位。

`levelFor` 是纯 `constexpr` 函数，4 种组合全部可在 PC 上单测，含 `static_assert`。

**`begin()` 里先写锁存器再 `pinMode`**

```cpp
writeRelayPin(false);          // 先写输出锁存器
pinMode(kRelayPin, OUTPUT);    // 再切模式
```

ESP32 上 `pinMode(pin, OUTPUT)` 会让引脚立刻输出 LOW。对低电平触发的模块，
这一瞬间就等于吸合，即使紧接着拉高，中间仍有微秒级脉冲，继电器会"啪"一下。

**ArduinoJson 的 `doc[key] | fallback` 对字符串形态的数字不转换**

JSON 里是 `"1"` 时该语法判为 `is<const char*>()` 直接返回默认值 `0`。
实测：`as<int>()=1 / is<const char*>()=1 / | 0 = 0`。
后果是继电器静默关闭且无任何报错。正确写法见 `CommandParser.cpp` 的
`getInt/getFloat`：先 `is<const char*>()` 分流，再 `as<int>()` 显式转换。

**阈值两边都持久化**

| | 存储 | 写入时机 | 校验 |
|---|---|---|---|
| 下位机 | NVS (`Preferences`) | 值变化时（Flash 寿命约 10 万次） | 读出时验 `lo < hi` |
| 上位机 | ini (`QSettings`) | `applyThresholds` 通过后 | 写入前 + 读出时都验 |

只存一边会导致重启后两边阈值不一致，界面用错误阈值报警。
两边读出来都要重新校验——配置文件/NVS 都可能被改坏。

---

## 四、测试体系

**总计 206 条断言，全部可在 PC 上跑，不需要硬件。**

### 上位机

```bash
cmake -S . -B build_verify_new
cmake --build build_verify_new
ctest --test-dir build_verify_new --output-on-failure
```

| 用例 | 内容 |
|---|---|
| `logic_check` | 134 断言：topic 匹配 / 编解码 / 报警边沿与死区 / 历史裁剪 / 阈值校验与持久化 / 回执状态机 / 陈旧检测 |
| `alarm_list_logic` | 报警列表索引与未确认计数 |
| `dialog_selftest` | QML Dialog 写法回归（含反例校准） |
| `app_smoke` | 启动 + 析构冒烟，守 `c0000374` 崩溃；统计 Qt 警告，>0 即失败 |

### 下位机

```bash
cmake -S test/host -B build_host -G "MinGW Makefiles"
cmake --build build_host
ctest --test-dir build_host --output-on-failure
```

| 用例 | 内容 |
|---|---|
| `test_command_parser` | 23 用例 / 63 断言：JSON 解析、字段缺失、类型异常、越界钳位、协议常量防漂移 |
| `test_relay_polarity` | 7 用例 / 9 断言：极性 4 种组合 + 编译期 `static_assert` + 反例校准 |

### 验证原则

**编译通过 + 能启动，证明不了逻辑正确。** 本项目已多次出现"能编译、能运行，
但功能静默失效"的情况（未确认计数不更新、30m 档与 5m 相同、回执字段被丢弃）。

对每个会改变行为的改动，都写一个**能直接复现原缺陷**的断言，
先看它变红，再改代码看它变绿。

断言框架本身也要验证——手写宏最大的风险是"宏写错导致永远 PASS"。
两个测试程序都带 `--selfcheck` 分支，故意制造失败确认退出码为 1：

```bash
./test_command_parser.exe --selfcheck   # 期望 FAIL 且退出码 1
```

---

## 五、构建与运行

### 下位机

```bash
cd E:/esp/Project/mqtt_esp32
pio run -t upload
pio device monitor
```

> **本机构建注意**：若出现 `*** [xxx.cpp.o] SHFileOperationW 失败: 0x2`，
> 不是工程问题——是 shell 的 `PYTHONPATH` 指向了 Python shim，
> SCons 清理中间文件时被拦。解法：`PYTHONPATH= pio run`。

启动日志会打印 `reset=` 复位原因。`BROWNOUT` 是供电跌落（继电器吸合瞬间电流
冲击），不是代码 bug；`PANIC` 才是栈溢出或异常。

### 上位机

用 Qt Creator 打开 `CMakeLists.txt`，或：

```bash
cmake -S . -B build
cmake --build build
```

### 硬件接线

| 功能 | GPIO | 说明 |
|---|---|---|
| 继电器 | 4 | 高电平触发（`kRelayActiveLow = false`） |
| 板载 RGB | 48 | WS2812 单总线，克隆板可能是 38 / 47 |

GPIO 33~37 被 Octal PSRAM 占用，45/46 是 strapping 引脚（上电电平不确定），
都不能接继电器。

**GPIO 不能直接驱负载**：单脚最大 40mA，RGB 灯三通道全开 60mA 就超了。
必须用 MOSFET（AO3400 小功率 / IRLZ44N 大功率，逻辑电平栅极）。
普通 IRF540 栅极阈值 4V，3.3V 驱动不完全导通，会发热烧掉。

---

## 六、已知限制

| 项 | 状态 |
|---|---|
| 下位机遥测 | **假数据**（`random(0,100)`），未接 DHT22 / ADC |
| 阈值本地判断 | 阈值已存 NVS，但设备侧还没有本地比较逻辑（等传感器接入） |
| Modbus RTU 通道 | 未开始（毕设规划的第二个通道） |
| 继电器极性 | 默认高电平触发，**未在真机确认** |
| 板载 RGB 引脚 | 默认 48，**未在真机确认**（可用 `probeCandidates()` 探测） |
| `loadThresholds()` 读取路径 | 无自动化测试（需新进程），靠人工重启验证 |

---

## 七、环境备忘

- PlatformIO 装在 `C:/.platformio/`（不是用户目录）
- Arduino-ESP32 **core 2.0.17**：`ledc` 用旧 API
  （`ledcSetup` + `ledcAttachPin` + `ledcWrite(ch, duty)`）。
  3.x 的 `ledcAttach(pin, freq, res)` 在这版**编译不过**
- 下位机单测走独立 CMake，不走 `pio test`；断言框架手写，不引入 Unity
  （固件代码不 include Unity，PlatformIO 的 LDF 会判定 unused 并自动删除）
