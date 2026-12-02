import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import mqttTest

// ===== 主框架：侧边栏导航 + 页面切换 =====
// 这里只做布局和路由。
// 数据全部来自 DeviceModel（C++ 侧用 Code 解码后暴露的属性），
// 不再在这里 JSON.parse，也不在这里判报警。
Window {
    id: root

    width: 1200
    height: 760
    visible: true
    title: qsTr("ESP32 工业设备监控")
    color: "#1e1e2e"

    property int currentPage: 0

    ListModel { id: alarmModel }

    // ===== 报警列表管理 =====
    // 集中在这里，是因为 ListModel 的裁剪会改变所有行的索引，
    // 如果页面自己记 selectedIndex，裁剪后就会指错行。
    property int selectedAlarm: -1

    // 未确认计数必须显式维护：
    // ListModel 的 setProperty 只改单元格内容，不会通知 count 变化，
    // 所以「绑定一个遍历 count 的函数」在确认某条后不会重新求值。
    property int pendingAlarms: 0

    function recountPending() {
        var n = 0;
        for (var i = 0; i < alarmModel.count; ++i)
            if (alarmModel.get(i).state !== "已确认") ++n;
        pendingAlarms = n;
    }

    function acknowledgeAlarm(index) {
        if (index < 0 || index >= alarmModel.count) return;
        alarmModel.setProperty(index, "state", "已确认");
        recountPending();
    }

    function acknowledgeAllAlarms() {
        for (var i = 0; i < alarmModel.count; ++i)
            if (alarmModel.get(i).state !== "已确认")
                alarmModel.setProperty(i, "state", "已确认");
        pendingAlarms = 0;
    }

    // C++ 判定产生报警 → 追加到列表
    Connections {
        target: DeviceModel
        function onAlarmRaised(kind, text) {
            alarmModel.append({
                time: Qt.formatTime(new Date(), "hh:mm:ss"),
                text: text,
                state: "未确认"
            });

            // 上限保护：堆几千条既无意义也拖慢渲染
            if (alarmModel.count > 500) {
                var drop = alarmModel.count - 500;
                alarmModel.remove(0, drop);
                // 裁剪后索引整体前移，选中项跟着调整，否则会指到别的行上
                if (root.selectedAlarm >= 0) {
                    root.selectedAlarm = Math.max(-1, root.selectedAlarm - drop);
                    alarmPage.selectedIndex = root.selectedAlarm;
                }
            }
            recountPending();
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ================= 侧边栏 =================
        Rectangle {
            Layout.preferredWidth: 180
            Layout.fillHeight: true
            color: "#181825"

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 6

                Label {
                    text: "ESP32 监控"
                    color: "#cdd6f4"
                    font.bold: true
                    font.pixelSize: 16
                    Layout.bottomMargin: 18
                }

                Repeater {
                    model: [
                        { name: "监控", icon: "📊" },
                        { name: "趋势", icon: "📈" },
                        { name: "报警", icon: "⚠️" },
                        { name: "设置", icon: "⚙️" }
                    ]

                    delegate: Rectangle {
                        Layout.fillWidth: true
                        height: 42
                        radius: 6
                        color: root.currentPage === index ? "#313145" : "transparent"

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            spacing: 10
                            Label { text: modelData.icon; font.pixelSize: 16 }
                            Label {
                                text: modelData.name
                                color: root.currentPage === index ? "#89b4fa" : "#cdd6f4"
                                font.pixelSize: 14
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.currentPage = index
                        }
                    }
                }

                Item { Layout.fillHeight: true }

                // 连接状态
                RowLayout {
                    spacing: 6
                    Rectangle {
                        width: 10; height: 10; radius: 5
                        color: AppMannager.mqtt.connected ? "#a6e3a1" : "#f38ba8"
                    }
                    Label {
                        text: AppMannager.mqtt.connected ? "已连接" : "未连接"
                        color: "#6c7086"
                        font.pixelSize: 12
                    }
                }
            }
        }

        // ================= 页面区 =================
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: root.currentPage

            MonitorPage {
                deviceStatus: DeviceModel.deviceStatus
                temp: DeviceModel.temp
                humi: DeviceModel.humi
                volt: DeviceModel.volt
                gas: DeviceModel.gas
                diffPressure: DeviceModel.diffPressure
                hasData: DeviceModel.hasData
                connected: AppMannager.mqtt.connected
                dataStale: DeviceModel.dataStale
                commandPending: DeviceModel.commandPending
                commandError: DeviceModel.commandError
                onToggleRelay: (relay) => AppMannager.setRelay(relay)
                onSetRgb: (r, g, b) => AppMannager.setRgb(r, g, b)
            }

            TrendPage {
                tempHistory: DeviceModel.tempHistory
                humiHistory: DeviceModel.humiHistory
                gasHistory: DeviceModel.gasHistory
                diffPressureHistory: DeviceModel.diffPressureHistory
                sampleCount: DeviceModel.historyCount
            }

            AlarmPage {
                id: alarmPage
                alarmModel: alarmModel
                pendingCount: root.pendingAlarms
                // 不写 selectedIndex: root.selectedAlarm 绑定，
                // 否则「绑定 + onXxxChanged 回写」会形成双向更新
                // 这里只让页面 → 父级单向同步，裁剪时父级再回写一次
                tempMin: DeviceModel.tempMin
                tempMax: DeviceModel.tempMax
                humiMin: DeviceModel.humiMin
                humiMax: DeviceModel.humiMax
                gasMax: DeviceModel.gasMax
                diffPressureMin: DeviceModel.diffPressureMin
                onSelectedIndexChanged: root.selectedAlarm = selectedIndex
                onClearAlarms: {
                    alarmModel.clear();
                    root.selectedAlarm = -1;
                    alarmPage.selectedIndex = -1;
                    root.pendingAlarms = 0;
                }
                onAcknowledgeRequested: (index) => root.acknowledgeAlarm(index)
                onAcknowledgeAllRequested: root.acknowledgeAllAlarms()
                onSaveThresholds: (tMin, tMax, hMin, hMax, gMax, dMin) => {
                    if (!DeviceModel.applyThresholds(tMin, tMax, hMin, hMax, gMax, dMin)) {
                        thresholdWarn.open();
                        return;
                    }
                    AppMannager.pushThresholds(tMin, tMax, hMin, hMax);
                }
            }

            SettingsPage {
                connected: AppMannager.mqtt.connected
                onConnectRequested: (ip, port, cid) => {
                    AppMannager.subscribeAll();
                    AppMannager.mqtt.connectToHost(ip, port, cid);
                }
                onDisconnectRequested: AppMannager.mqtt.disconnectFromHost()
            }
        }
    }

    // ===== 自测入口（正常启动不跑）=====
    //   appmqttTest.exe --selftest-dialog
    // 把两个对话框各开关一次，配合 dialog_selftest 的探针一起用于回归。
    // 主程序是 WIN32_EXECUTABLE，没有控制台，所以这里只负责触发动作；
    // 判定"有没有绑定循环"由控制台版的探针程序做（tests/dialog_selftest.cpp）。
    Component.onCompleted: {
        if (Qt.application.arguments.indexOf("--selftest-dialog") === -1)
            return;
        thresholdWarn.open();
        thresholdWarn.close();
        errorDialog.errText = "自测错误文本";
        errorDialog.open();
        errorDialog.close();
        console.log("[selftest] 两个对话框开关完成");
        Qt.quit();
    }

    // ===== 提示对话框 =====
    //
    // 【不要自定义 contentItem】
    //
    // 踩过的坑，写清楚免得改回去：
    // 只要写了 `contentItem: Label {...}`，启动时必然刷出
    //     QML Dialog: Binding loop detected for property "implicitWidth"
    //
    // 原因：Dialog.implicitWidth 是
    //     max(header.implicitWidth, contentItem.implicitWidth, footer.implicitWidth)
    // 而交上来的 Label 自己又要按「父级给的宽度」换行 → Label.implicitWidth
    // 反过来依赖 Dialog 的宽度。环就是这么形成的。
    // 试过补 implicitWidth: 320，没用 —— Qt 6.5 里 Label.implicitWidth 是只读的
    // （会直接报 Invalid property assignment），补不上。
    //
    // 正确做法：什么都不写，把 Label 当子项丢进去。
    // Dialog 的默认 contentItem 是普通 Item，会给子项分配尺寸，
    // 环断开了，宽度由内容自然撑开。
    //
    // 另外：不要给 Dialog 挂 anchors。它派生自 Popup，Popup 用 x/y 定位，
    // 再叠加 anchors 就是两套定位机制互抢。Dialog 默认已经居中，不写就行。
    Dialog {
        id: thresholdWarn
        title: "阈值无效"
        modal: true
        standardButtons: Dialog.Ok

        Label {
            text: "数值无法解析，或下限不小于上限。\n请检查后重试。"
            color: "#cdd6f4"
        }
    }

    Dialog {
        id: errorDialog
        property string errText: ""
        title: "连接错误"
        modal: true
        standardButtons: Dialog.Ok

        Label {
            text: errorDialog.errText
            color: "#f38ba8"
        }
    }

    Connections {
        target: AppMannager.mqtt
        function onErrorOccurred(err) {
            errorDialog.errText = err;
            errorDialog.open();
        }
    }
}
