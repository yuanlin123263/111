import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// ===== 趋势页：历史曲线（温度/湿度） + 时间范围选择 =====
//
// 时间范围怎么实现：
// C++ 侧按"最新 300 个点"保存历史（环形裁剪），
// 这里的 1m / 5m / 30m 只决定"画最后多少个点"。
// 不按真实时间戳裁剪，是因为设备时间戳可能为 0 或没对时，
// 按点数更稳，语义也和 C++ 的环形缓冲一致。
Item {
    id: page

    property var  tempHistory: []
    property var  humiHistory: []

    // 气体 / 差压历史。
    //
    // 为什么必须声明：Main.qml 里对 TrendPage 赋值了这两个属性，QML 对
    // 「给不存在的属性赋值」是直接报错（Cannot assign to non-existent
    // property），而且会连带整个根对象创建失败 —— 表现是程序启动即退出，
    // 只留一行 QML 报错。属性名必须是接口的一部分，不能只写在使用处。
    //
    // 暂时不画：SHT30 只有温湿度，MQ-2 与 SDP810 还没接，量程没定。
    // 等传感器接上、量程确定后，再在下面加第二张图专用这两个序列。
    property var  gasHistory: []
    property var  diffPressureHistory: []
    property int  sampleCount: 0          // 显示用：当前已缓存点数
    property string timeRange: "1m"       // "1m" / "5m" / "30m"

    // 各时间范围对应的显示点数（按 1Hz 上报估算）
    // 30m 需要 1800 点，C++ 侧历史缓冲与之保持一致（kMaxSamples = 1800）。
    // 若缓冲比这里小，"5m"和"30m"会画出完全相同的曲线 —— 之前就是这样。
    readonly property var rangeMap: ({ "1m": 60, "5m": 300, "30m": 1800 })
    readonly property int visibleCount: rangeMap[timeRange] || 60

    function tail(arr, n) {
        if (!arr) return [];
        if (arr.length <= n) return arr;
        return arr.slice(arr.length - n);
    }

    // X 轴刻度：右端是"现在"，往左推时间
    function tickLabel(i) {
        var span = timeRange === "1m" ? 60 : (timeRange === "5m" ? 300 : 1800);
        var sec = Math.round(span * (1 - i / 4));
        if (sec === 0) return "现在";
        if (sec < 60) return "-" + sec + "s";
        return "-" + Math.round(sec / 60) + "m";
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 14

        // 标题 + 时间范围
        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Label {
                text: "历史趋势"
                color: "#cdd6f4"
                font.bold: true
                font.pixelSize: 20
            }

            Item { Layout.fillWidth: true }

            ButtonGroup { id: rangeGroup }

            Repeater {
                model: [
                    { label: "1 分钟", key: "1m" },
                    { label: "5 分钟", key: "5m" },
                    { label: "30 分钟", key: "30m" }
                ]
                delegate: Button {
                    text: modelData.label
                    checkable: true
                    checked: page.timeRange === modelData.key
                    ButtonGroup.group: rangeGroup
                    onClicked: page.timeRange = modelData.key
                }
            }
        }

        // ===== 曲线 =====
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: 10
            color: "#2a2a3e"

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 6

                Label {
                    text: "温度 / 湿度   已缓存 " + page.sampleCount + " 点"
                    color: "#cdd6f4"
                    font.bold: true
                    font.pixelSize: 14
                }

                Canvas {
                    id: chart
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    onPaint: {
                        var ctx = getContext("2d");
                        ctx.clearRect(0, 0, width, height);

                        var padL = 40, padR = 44, padT = 10, padB = 22;
                        var w = width - padL - padR;
                        var h = height - padT - padB;
                        if (w <= 0 || h <= 0) return;

                        ctx.font = "10px sans-serif";

                        // ---- Y 轴（左：温度 0~50）----
                        ctx.textAlign = "right";
                        ctx.textBaseline = "middle";
                        for (var v = 0; v <= 50; v += 10) {
                            var y = padT + h - v / 50 * h;
                            ctx.strokeStyle = "#45475a";
                            ctx.lineWidth = 1;
                            ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(padL + w, y); ctx.stroke();
                            ctx.fillStyle = "#6c7086";
                            ctx.fillText(v, padL - 4, y);
                        }

                        // ---- Y 轴（右：湿度 0~100）----
                        ctx.textAlign = "left";
                        for (var v2 = 0; v2 <= 100; v2 += 25) {
                            var y2 = padT + h - v2 / 100 * h;
                            ctx.fillStyle = "#6c7086";
                            ctx.fillText(v2, padL + w + 4, y2);
                        }

                        // ---- 轴 ----
                        ctx.strokeStyle = "#6c7086";
                        ctx.beginPath(); ctx.moveTo(padL, padT); ctx.lineTo(padL, padT + h); ctx.stroke();
                        ctx.beginPath(); ctx.moveTo(padL, padT + h); ctx.lineTo(padL + w, padT + h); ctx.stroke();

                        // ---- X 轴刻度（随范围变化，右端是"现在"）----
                        ctx.textAlign = "center";
                        ctx.textBaseline = "top";
                        for (var i = 0; i <= 4; i++) {
                            var x = padL + w * i / 4;
                            ctx.fillStyle = "#6c7086";
                            ctx.fillText(page.tickLabel(i), x, padT + h + 4);
                        }

                        var tempData = page.tail(page.tempHistory, page.visibleCount);
                        var humiData = page.tail(page.humiHistory, page.visibleCount);

                        // 按 visibleCount 归一，而不是按数据长度归一：
                        // 刚连上只有几个点时曲线从左侧"长出来"，
                        // 不会出现两个点被拉伸铺满整个宽度的情况。
                        var span = Math.max(1, page.visibleCount - 1);

                        function drawSeries(data, minV, maxV, color) {
                            if (data.length < 2) return;
                            ctx.strokeStyle = color;
                            ctx.lineWidth = 2;
                            ctx.beginPath();
                            var offset = span - (data.length - 1);
                            for (var j = 0; j < data.length; j++) {
                                var t = Math.max(minV, Math.min(maxV, data[j]));
                                var xx = padL + w * (offset + j) / span;
                                var yy = padT + h - (t - minV) / (maxV - minV) * h;
                                if (j === 0) ctx.moveTo(xx, yy); else ctx.lineTo(xx, yy);
                            }
                            ctx.stroke();
                        }

                        drawSeries(tempData, 0, 50, "#89b4fa");
                        drawSeries(humiData, 0, 100, "#a6e3a1");
                    }
                }
            }
        }

        // 图例
        RowLayout {
            spacing: 16
            Rectangle { width: 14; height: 3; color: "#89b4fa" }
            Label { text: "温度 (°C)"; color: "#6c7086"; font.pixelSize: 12 }
            Rectangle { width: 14; height: 3; color: "#a6e3a1" }
            Label { text: "湿度 (%)"; color: "#6c7086"; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
        }
    }

    onTempHistoryChanged: chart.requestPaint()
    onHumiHistoryChanged: chart.requestPaint()
    onSampleCountChanged: chart.requestPaint()
    onTimeRangeChanged: chart.requestPaint()
    onWidthChanged: chart.requestPaint()
    onHeightChanged: chart.requestPaint()
}
