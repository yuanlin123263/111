import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// ===== 报警页：报警列表 + 阈值设置 =====
Item {
    id: page

    property var  alarmModel: null
    property real tempMin: 10
    property real tempMax: 35
    property real humiMin: 20
    property real humiMax: 80
    // 气体上限与压差下限：DeviceModel 里已有的报警判据。
    // 不声明的话 Main.qml 赋值同样会报 non-existent property，
    // 和 TrendPage 那次是同一个坑。
    property real gasMax: 50
    property real diffPressureMin: 2

    signal clearAlarms()
    signal saveThresholds(real tempMin, real tempMax, real humiMin, real humiMax,
                          real gasMax, real diffPressureMin)
    signal acknowledgeRequested(int index)
    signal acknowledgeAllRequested()

    // 选中行由父级持有：ListModel 裁剪会改变索引，
    // 状态放在页面里的话裁剪后就会指错行
    property int selectedIndex: -1

    // 未确认条数由父级维护。
    // 不在这里用 readonly property 遍历 count 计算：ListModel 的 setProperty
    // 只改单元格内容、不通知 count 变化，绑定不会重新求值，
    // 结果就是"确认了一条，标题上的数字不动"。
    property int pendingCount: 0

    // 外部阈值变化时同步回输入框（例如保存成功、或保存被拒绝后回退）
    // 这两个函数在阈值属性变化时被调用，和用户输入互不干扰
    function syncFields() {
        tempMinField.text = page.tempMin.toString();
        tempMaxField.text = page.tempMax.toString();
        humiMinField.text = page.humiMin.toString();
        humiMaxField.text = page.humiMax.toString();
        gasMaxField.text  = page.gasMax.toString();
        diffPMinField.text = page.diffPressureMin.toString();
    }

    onTempMinChanged: syncFields()
    onTempMaxChanged: syncFields()
    onHumiMinChanged: syncFields()
    onHumiMaxChanged: syncFields()
    onGasMaxChanged: syncFields()
    onDiffPressureMinChanged: syncFields()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 14

        Label {
            text: "报警"
            color: "#cdd6f4"
            font.bold: true
            font.pixelSize: 20
        }

        // ===== 报警列表 =====
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: 10
            color: "#2a2a3e"

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    Label { text: "报警记录"; color: "#cdd6f4"; font.bold: true; font.pixelSize: 14 }
                    Label {
                        text: page.pendingCount > 0 ? "（" + page.pendingCount + " 条未确认）" : ""
                        color: "#f9e2af"
                        font.pixelSize: 12
                    }
                    Item { Layout.fillWidth: true }
                    Button {
                        text: "确认选中"
                        enabled: page.selectedIndex >= 0
                        onClicked: page.acknowledgeRequested(page.selectedIndex)
                    }
                    Button {
                        text: "全部确认"
                        enabled: page.pendingCount > 0
                        onClicked: page.acknowledgeAllRequested()
                    }
                    Button { text: "清空"; onClicked: page.clearAlarms() }
                }

                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    model: page.alarmModel
                    clip: true
                    spacing: 2

                    delegate: Rectangle {
                        width: ListView.view.width
                        height: 34
                        radius: 4
                        // 已确认的报警淡出显示，操作员能一眼看出一片绿里还有哪行是黄的
                        color: index === page.selectedIndex
                               ? "#45475a"
                               : (index % 2 === 0 ? "#313145" : "transparent")
                        opacity: model.state === "已确认" ? 0.55 : 1.0

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 6
                            spacing: 12
                            Label { text: model.time; color: "#6c7086"; font.pixelSize: 12 }
                            Label {
                                text: model.text
                                color: model.state === "已确认" ? "#6c7086" : "#f38ba8"
                                font.pixelSize: 13
                            }
                            Item { Layout.fillWidth: true }
                            Label {
                                text: model.state
                                color: model.state === "已确认" ? "#a6e3a1" : "#f9e2af"
                                font.pixelSize: 12
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            // 单击选中；再点一次已选中的行就确认它
                            onClicked: {
                                if (page.selectedIndex === index)
                                    page.acknowledgeRequested(index);
                                else
                                    page.selectedIndex = index;
                            }
                        }
                    }
                }
            }
        }

        // ===== 阈值设置 =====
        Rectangle {
            Layout.fillWidth: true
            // 130 → 186：多了一行（气体上限 / 压差下限）。
            // 高度写死而不是用 implicitHeight，原因同 MonitorPage：
            // 在 ColumnLayout 里对 anchors.fill 的 ColumnLayout 取 implicitHeight 会成环。
            Layout.preferredHeight: 186
            radius: 10
            color: "#2a2a3e"

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 10

                Label { text: "阈值设置"; color: "#cdd6f4"; font.bold: true; font.pixelSize: 14 }

                RowLayout {
                    spacing: 10

                    Label { text: "温度下限"; color: "#6c7086"; font.pixelSize: 12 }
                    TextField {
                        id: tempMinField
                        text: page.tempMin.toString()
                        Layout.preferredWidth: 70
                        validator: DoubleValidator { locale: "C" }
                    }
                    Label { text: "上限"; color: "#6c7086"; font.pixelSize: 12 }
                    TextField {
                        id: tempMaxField
                        text: page.tempMax.toString()
                        Layout.preferredWidth: 70
                        validator: DoubleValidator { locale: "C" }
                    }

                    Item { width: 24 }

                    Label { text: "湿度下限"; color: "#6c7086"; font.pixelSize: 12 }
                    TextField {
                        id: humiMinField
                        text: page.humiMin.toString()
                        Layout.preferredWidth: 70
                        validator: DoubleValidator { locale: "C" }
                    }
                    Label { text: "上限"; color: "#6c7086"; font.pixelSize: 12 }
                    TextField {
                        id: humiMaxField
                        text: page.humiMax.toString()
                        Layout.preferredWidth: 70
                        validator: DoubleValidator { locale: "C" }
                    }

                    Item { Layout.fillWidth: true }

                    Button {
                        text: "保存"
                        // 六个数一起提交：DeviceModel::applyThresholds 的签名就是六个，
                        // 少传两个会变成 undefined → NaN，校验必然失败，
                        // 表现是"点保存永远弹阈值无效"。
                        onClicked: page.saveThresholds(parseFloat(tempMinField.text),
                                                       parseFloat(tempMaxField.text),
                                                       parseFloat(humiMinField.text),
                                                       parseFloat(humiMaxField.text),
                                                       parseFloat(gasMaxField.text),
                                                       parseFloat(diffPMinField.text))
                    }
                }

                // 气体与压差的阈值：目前只在上位机判定。
                // 设备端 threshold 只有 0=温度 / 1=湿度两个通道，
                // 这两个值不会下发，等 MQ-2 / SDP810 接入后再补协议。
                RowLayout {
                    spacing: 10

                    Label { text: "气体上限"; color: "#6c7086"; font.pixelSize: 12 }
                    TextField {
                        id: gasMaxField
                        text: page.gasMax.toString()
                        Layout.preferredWidth: 70
                        validator: DoubleValidator { locale: "C" }
                    }

                    Item { width: 24 }

                    Label { text: "压差下限"; color: "#6c7086"; font.pixelSize: 12 }
                    TextField {
                        id: diffPMinField
                        text: page.diffPressureMin.toString()
                        Layout.preferredWidth: 70
                        validator: DoubleValidator { locale: "C" }
                    }

                    Label {
                        text: "（这两项目前只在上位机判定）"
                        color: "#585b70"
                        font.pixelSize: 11
                    }

                    Item { Layout.fillWidth: true }
                }
            }
        }
    }
}
