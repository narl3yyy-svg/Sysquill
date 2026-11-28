import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import SysquillUi

ScrollView {
    id: page
    signal navigate(int index)
    contentWidth: availableWidth
    clip: true

    readonly property int cols: availableWidth > 1050 ? 3 : 2

    ColumnLayout {
        x: 20
        width: page.availableWidth - 40
        spacing: 16

        Item { Layout.preferredHeight: 4 }

        PageHeader {
            title: qsTr("Overview")
            subtitle: Sys.osName + "  ·  Linux " + Sys.kernel + "  ·  " + Sys.cpuModel
        }

        GridLayout {
            Layout.fillWidth: true
            columns: page.cols
            columnSpacing: 16
            rowSpacing: 16

            // CPU
            Card {
                title: qsTr("CPU"); iconName: "cpu"; clickable: true; onClicked: page.navigate(2)
                Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.fillHeight: true
                RowLayout {
                    Label { text: Sys.cpuUsage.toFixed(0) + " %"; font.pixelSize: 30; font.bold: true; color: Theme.cpu }
                    Item { Layout.fillWidth: true }
                    ColumnLayout {
                        spacing: 0
                        Label { Layout.alignment: Qt.AlignRight; text: Sys.formatMhz(Sys.cpuMhz) }
                        Label {
                            Layout.alignment: Qt.AlignRight
                            text: Sys.cpuTemp > 0 ? Sys.cpuTemp.toFixed(0) + " °C" : ""
                            color: Theme.tempColor(Sys.cpuTemp)
                        }
                    }
                }
                GraphBox { Layout.fillWidth: true; Layout.preferredHeight: 90; values: Sys.cpuHistory; color: Theme.cpu; maxValue: 100 }
                Label { text: qsTr("Load %1").arg(Sys.loadAvg.map(v => v.toFixed(2)).join("  ")); color: Theme.muted }
            }

            // Memory
            Card {
                id: memCard; title: qsTr("Memory"); iconName: "media-flash"; clickable: true; onClicked: page.navigate(3)
                Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.fillHeight: true
                readonly property real frac: Sys.memory.total > 0 ? Sys.memory.used / Sys.memory.total : 0
                RowLayout {
                    Label { text: (memCard.frac * 100).toFixed(0) + " %"; font.pixelSize: 30; font.bold: true; color: Theme.memory }
                    Item { Layout.fillWidth: true }
                    Label { text: Sys.formatBytes(Sys.memory.used) + " / " + Sys.formatBytes(Sys.memory.total) }
                }
                GraphBox { Layout.fillWidth: true; Layout.preferredHeight: 90; values: Sys.memHistory; color: Theme.memory; maxValue: 100 }
                Label {
                    text: Sys.memory.swapTotal > 0
                          ? qsTr("Swap %1 / %2").arg(Sys.formatBytes(Sys.memory.swapUsed)).arg(Sys.formatBytes(Sys.memory.swapTotal))
                          : qsTr("No swap")
                    color: Theme.muted
                }
            }

            // GPU
            Card {
                title: qsTr("GPU"); iconName: "video-display"; clickable: true; onClicked: page.navigate(6)
                subtitle: Sys.gpu.present ? Sys.gpu.name : ""
                Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.fillHeight: true
                RowLayout {
                    Label {
                        text: Sys.gpu.present ? Sys.gpu.busy.toFixed(0) + " %" : qsTr("Not detected")
                        font.pixelSize: Sys.gpu.present ? 30 : 18; font.bold: true; color: Theme.gpu
                    }
                    Item { Layout.fillWidth: true }
                    ColumnLayout {
                        spacing: 0
                        Label { Layout.alignment: Qt.AlignRight; text: Sys.gpu.present ? Sys.formatMhz(Sys.gpu.curMhz) : "" }
                        Label {
                            Layout.alignment: Qt.AlignRight
                            text: Sys.gpu.tempC >= 0 ? Sys.gpu.tempC.toFixed(0) + " °C" : ""
                            color: Theme.tempColor(Sys.gpu.tempC)
                        }
                    }
                }
                GraphBox { Layout.fillWidth: true; Layout.preferredHeight: 90; values: Sys.gpu.history || []; color: Theme.gpu; maxValue: 100 }
                Label {
                    text: {
                        const parts = []
                        if (Sys.gpu.memTotal > 0)
                            parts.push(qsTr("VRAM %1 / %2").arg(Sys.formatBytes(Sys.gpu.memUsed)).arg(Sys.formatBytes(Sys.gpu.memTotal)))
                        if (Sys.gpu.powerW >= 0)
                            parts.push(Sys.gpu.powerW.toFixed(0) + " W")
                        const e = (Sys.gpu.engines || []).find(x => x.name === "video" || x.name === "vcs" || x.name === "dec")
                        if (e)
                            parts.push(qsTr("Video %1 %").arg(e.util.toFixed(0)))
                        return parts.join("   ·   ")
                    }
                    color: Theme.muted
                }
            }

            // Disks
            Card {
                title: qsTr("Drives"); iconName: "drive-harddisk"; clickable: true; onClicked: page.navigate(4)
                subtitle: {
                    let hottest = -1
                    for (const d of Sys.disks) hottest = Math.max(hottest, d.tempC)
                    return "R " + Sys.formatRate(Sys.diskRead) + "   W " + Sys.formatRate(Sys.diskWrite)
                        + (hottest >= 0 ? "   ·   " + qsTr("hottest %1 °C").arg(hottest.toFixed(0)) : "")
                }
                Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 2; Layout.columnSpan: 2
                Repeater {
                    model: Sys.disks.length
                    delegate: RowLayout {
                        required property int index
                        readonly property var d: Sys.disks[index] || ({})
                        Layout.fillWidth: true
                        spacing: 12
                        Label {
                            text: d.label ? d.label : d.mount
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                            Layout.preferredWidth: 130
                        }
                        Label { text: d.mount; color: Theme.muted; elide: Text.ElideMiddle; Layout.preferredWidth: 110 }
                        UsageBar { Layout.fillWidth: true; value: d.usedFraction || 0; barColor: Theme.usageColor(d.usedFraction || 0) }
                        Label {
                            text: qsTr("%1 free of %2").arg(Sys.formatBytes(d.avail)).arg(Sys.formatBytes(d.total))
                            Layout.preferredWidth: 170
                            horizontalAlignment: Text.AlignRight
                        }
                        Label {
                            text: d.tempC >= 0 ? d.tempC.toFixed(0) + " °C" : "–"
                            color: d.tempC >= 0 ? Theme.driveTempColor(d.tempC) : Theme.muted
                            font.weight: Font.DemiBold
                            Layout.preferredWidth: 48
                            horizontalAlignment: Text.AlignRight
                            ToolTip.visible: d.tempC < 0 && hover.hovered
                            ToolTip.text: d.rotational
                                ? qsTr("This drive reports no temperature. Load the drivetemp kernel module to see it.")
                                : qsTr("This drive reports no temperature.")
                            HoverHandler { id: hover }
                        }
                    }
                }
            }

            // Network
            Card {
                title: qsTr("Network"); iconName: "network-wired"; clickable: true; onClicked: page.navigate(5)
                Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.fillHeight: true
                RowLayout {
                    spacing: 18
                    Stat { label: qsTr("Download"); value: Sys.formatRate(Sys.netRx); accent: Theme.rx }
                    Stat { label: qsTr("Upload"); value: Sys.formatRate(Sys.netTx); accent: Theme.tx }
                }
                GraphBox {
                    Layout.fillWidth: true; Layout.preferredHeight: 70
                    values: Sys.netRxHistory; values2: Sys.netTxHistory
                    color: Theme.rx; color2: Theme.tx; minAutoMax: 1024
                    scaleFormatter: (m) => Sys.formatRate(m)
                }
            }

            // Top processes
            Card {
                title: qsTr("Busiest processes"); iconName: "view-list-details"; clickable: true; onClicked: page.navigate(1)
                Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.fillHeight: true
                Repeater {
                    model: Sys.topProcesses.length
                    delegate: RowLayout {
                        required property int index
                        readonly property var p: Sys.topProcesses[index] || ({})
                        Layout.fillWidth: true
                        Label { text: p.name || ""; elide: Text.ElideRight; Layout.fillWidth: true }
                        Label { text: Sys.formatBytes(p.rss); color: Theme.muted }
                        Label {
                            text: (p.cpu || 0).toFixed(1) + " %"
                            Layout.preferredWidth: 56
                            horizontalAlignment: Text.AlignRight
                            font.weight: Font.DemiBold
                        }
                    }
                }
                Item { Layout.fillHeight: true }
            }

            // System
            Card {
                id: sysCard
                title: qsTr("System"); iconName: "computer"
                subtitle: Sys.hostname
                Layout.fillWidth: true; Layout.preferredWidth: 2; Layout.fillHeight: true; Layout.columnSpan: 2
                readonly property var rows: (Sys.systemInfo || []).concat([
                    { label: qsTr("Uptime"), value: Sys.formatDuration(Sys.uptime) },
                    { label: qsTr("Booted"), value: new Date(Date.now() - Sys.uptime * 1000).toLocaleString(Qt.locale(), Locale.ShortFormat) },
                    { label: qsTr("Processes"), value: qsTr("%1 (%2 threads)").arg(Sys.procCount).arg(Sys.threadCount) }
                ])
                // Split into two columns of about the same height (some values span several lines)
                readonly property int half: {
                    const lines = rows.map(r => String(r.value).split("\n").length)
                    const total = lines.reduce((x, y) => x + y, 0)
                    let acc = 0
                    for (let i = 0; i < lines.length; ++i) {
                        acc += lines[i]
                        if (acc >= total / 2)
                            return acc - lines[i] / 2 > total / 2 ? i : i + 1
                    }
                    return rows.length
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 24
                    Repeater {
                        model: sysCard.width > 640 ? 2 : 1
                        delegate: GridLayout {
                            id: grid
                            required property int index
                            readonly property var part: sysCard.width > 640
                                ? sysCard.rows.slice(index * sysCard.half, (index + 1) * sysCard.half)
                                : sysCard.rows
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            Layout.alignment: Qt.AlignTop
                            columns: 2
                            columnSpacing: 16
                            rowSpacing: 4
                            Repeater {
                                model: grid.part.length * 2
                                delegate: Label {
                                    required property int index
                                    readonly property var row: grid.part[Math.floor(index / 2)] || ({})
                                    readonly property bool isLabel: index % 2 === 0
                                    text: isLabel ? (row.label || "") : (row.value || "")
                                    color: isLabel ? Theme.muted : Theme.text
                                    Layout.alignment: Qt.AlignTop
                                    Layout.fillWidth: !isLabel
                                    elide: isLabel ? Text.ElideNone : Text.ElideRight
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
