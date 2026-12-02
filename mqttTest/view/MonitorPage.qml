import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// ===== 监控页：设备状态 + 实时数值卡片 + 快捷控制 =====
Item {
    id: page

    // 数据（外部绑定）
    property string deviceStatus: "-"
    property real temp: 0
    property real humi: 0
    property real volt: 0
    property real gas: 0
    property real diffPressure: 0
    property bool connected: false
    property bool hasData: false

    // 数据是否已过期（收到过数据，但超过阈值没有再收到）
    property bool dataStale: false

    // 指令执行状态（外部绑定 DeviceModel）
    // 下发期间按钮置灰，避免连点产生多条指令；
    // 超时或设备回 ok=false 时把原因显示出来。
    property bool   commandPending: false
    property string commandError: ""

    signal toggleRelay(int relay)
    signal setRgb(int r, int g, int b)

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 14

        // 标题 + 设备状态
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Label {
                text: "实时监控"
                color: "#cdd6f4"
                font.bold: true
                font.pixelSize: 20
            }

            Item { Layout.fillWidth: true }

            Rectangle {
                width: 10; height: 10; radius: 5
                // 数据过期时点变黄：设备"在线"但数据不再更新，
                // 用红色会和"真的离线"混淆，两者处理方式不同
                color: page.dataStale ? "#f9e2af"
                     : page.deviceStatus === "online" ? "#a6e3a1" : "#f38ba8"
            }
            Label {
                text: "设备: " + page.deviceStatus
                color: "#cdd6f4"
                font.pixelSize: 13
            }

            // 数据过期提示。hasData 为 false（还没收到过数据）时不显示，
            // 那种情况由"设备: -"和连接状态表达，再挂一条会重复。
            Label {
                visible: page.dataStale
                text: "（数据已过期）"
                color: "#f9e2af"
                font.pixelSize: 12
            }
        }

        // ===== 实时数值卡片 =====
        // model 里只放"标题/单位/颜色"这类静态信息，
        // 数值单独用数组索引取，否则把 page.temp 塞进 modelData 会建立一次性快照，
        // 数值变了卡片不会更新（JS 对象里的值是求值时的副本）。
        RowLayout {
            Layout.fillWidth: true
            spacing: 14

            Repeater {
                model: [
                    { title: "温度",   unit: "°C", color: "#89b4fa" },
                    { title: "湿度",   unit: "%",  color: "#a6e3a1" },
                    { title: "电压",   unit: "V",  color: "#f9e2af" },
                    { title: "可燃气体", unit: "",   color: "#fab387" },
                    { title: "微差压",  unit: "Pa", color: "#cba6f7" }
                ]

                delegate: Rectangle {
                    readonly property real value:
                        index === 0 ? page.temp
                      : index === 1 ? page.humi
                      : index === 2 ? page.volt
                      : index === 3 ? page.gas
                                    : page.diffPressure

                    Layout.fillWidth: true
                    height: 130
                    radius: 10
                    color: "#2a2a3e"

                    ColumnLayout {
                        anchors.centerIn: parent
                        spacing: 6

                        Label {
                            text: modelData.title
                            color: "#6c7086"
                            font.pixelSize: 13
                        }
                        Label {
                            text: page.hasData ? value.toFixed(index === 4 ? 2 : 1) : "--"
                            color: modelData.color
                            font.bold: true
                            font.pixelSize: 32
                        }
                        Label {
                            text: modelData.unit
                            color: "#6c7086"
                            font.pixelSize: 12
                        }
                    }
                }
            }
        }

        // ===== 快捷控制 =====
        Rectangle {
            Layout.fillWidth: true
            // 从 110 加到 160：多了一行颜色按钮。
            // 高度是写死的而不是用 implicitHeight —— 卡片在 ColumnLayout 里，
            // 用 anchors.fill 的 ColumnLayout 的 implicitHeight 会形成绑定循环。
            Layout.preferredHeight: 160
            radius: 10
            color: "#2a2a3e"

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 8

                Label {
                    text: "快捷控制"
                    color: "#cdd6f4"
                    font.bold: true
                    font.pixelSize: 14
                }

                RowLayout {
                    spacing: 10
                    Button {
                        text: "开灯"
                        // 等待回执期间禁用：指令是异步的，连点会重复下发
                        enabled: page.connected && !page.commandPending
                        onClicked: page.toggleRelay(1)
                    }
                    Button {
                        text: "关灯"
                        enabled: page.connected && !page.commandPending
                        onClicked: page.toggleRelay(0)
                    }
                    Item { Layout.fillWidth: true }

                    // 指令状态提示。放在这一行里而不是单独占一行，
                    // 是为了不改变卡片高度（原来固定 110，加一行会溢出）。
                    Label {
                        visible: page.commandPending || page.commandError.length > 0
                        text: page.commandPending ? "下发中…" : page.commandError
                        color: page.commandPending ? "#f9e2af" : "#f38ba8"
                        font.pixelSize: 12
                        elide: Text.ElideRight
                        Layout.maximumWidth: 260
                    }
                }

                // ===== 颜色（板载 WS2812）=====
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Label {
                        text: "颜色"
                        color: "#a6adc8"
                        font.pixelSize: 12
                    }

                    // 预设色而不是色轮：这一版的目的是验证
                    // 「指令 → 解析 → 驱动」链路是否通，色轮是后面的事。
                    Repeater {
                        model: [
                            { swatch: "#45475a", r: 0,   g: 0,   b: 0   },
                            { swatch: "#f38ba8", r: 255, g: 0,   b: 0   },
                            { swatch: "#a6e3a1", r: 0,   g: 255, b: 0   },
                            { swatch: "#89b4fa", r: 0,   g: 0,   b: 255 },
                            { swatch: "#f9e2af", r: 255, g: 255, b: 0   },
                            { swatch: "#cdd6f4", r: 255, g: 255, b: 255 }
                        ]
                        delegate: Rectangle {
                            width: 24; height: 24; radius: 12
                            color: modelData.swatch
                            border.color: "#6c7086"
                            border.width: 1
                            // 下发期间禁用，和继电器按钮保持一致：
                            // 连点会连发多条指令，回执对不上
                            enabled: page.connected && !page.commandPending
                            opacity: enabled ? 1.0 : 0.35

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: page.setRgb(modelData.r,
                                                       modelData.g,
                                                       modelData.b)
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }
                }
            }
        }

        Item { Layout.fillHeight: true }
    }
}
