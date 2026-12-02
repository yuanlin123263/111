import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// ===== 设置页：连接配置 =====
Item {
    id: page

    property string brokerIp: "127.0.0.1"
    property int    brokerPort: 1883
    property string clientId: "qt_ui_01"
    property bool   connected: false

    signal connectRequested(string ip, int port, string clientId)
    signal disconnectRequested()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 14

        Label {
            text: "设置"
            color: "#cdd6f4"
            font.bold: true
            font.pixelSize: 20
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 270
            radius: 10
            color: "#2a2a3e"

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12

                Label { text: "MQTT 连接"; color: "#cdd6f4"; font.bold: true; font.pixelSize: 14 }

                RowLayout {
                    spacing: 10
                    Label { text: "Broker IP"; color: "#6c7086"; font.pixelSize: 13; Layout.preferredWidth: 90 }
                    TextField { id: ipField; text: page.brokerIp; Layout.fillWidth: true }
                }

                RowLayout {
                    spacing: 10
                    Label { text: "端口"; color: "#6c7086"; font.pixelSize: 13; Layout.preferredWidth: 90 }
                    TextField { id: portField; text: page.brokerPort.toString(); Layout.preferredWidth: 140 }
                }

                RowLayout {
                    spacing: 10
                    Label { text: "Client ID"; color: "#6c7086"; font.pixelSize: 13; Layout.preferredWidth: 90 }
                    TextField { id: clientIdField; text: page.clientId; Layout.fillWidth: true }
                }

                RowLayout {
                    spacing: 10
                    Button {
                        text: page.connected ? "断开" : "连接"
                        onClicked: {
                            if (page.connected)
                                page.disconnectRequested();
                            else
                                page.connectRequested(ipField.text,
                                                      parseInt(portField.text),
                                                      clientIdField.text);
                        }
                    }
                    Rectangle {
                        width: 10; height: 10; radius: 5
                        color: page.connected ? "#a6e3a1" : "#f38ba8"
                    }
                    Label {
                        text: page.connected ? "已连接" : "未连接"
                        color: "#cdd6f4"
                        font.pixelSize: 13
                    }
                    Item { Layout.fillWidth: true }
                }
            }
        }

        Item { Layout.fillHeight: true }
    }
}
