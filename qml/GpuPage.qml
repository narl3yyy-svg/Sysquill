import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import SysquillUi

ScrollView {
    id: page
    contentWidth: availableWidth
    clip: true
    readonly property var g: Sys.gpu
    readonly property var gpus: Sys.gpus || []

    ColumnLayout {
        x: 20
        width: page.availableWidth - 40
        spacing: 16

        Item { Layout.preferredHeight: 4 }

        RowLayout {
            Layout.fillWidth: true
            spacing: 16
            PageHeader {
                title: qsTr("GPU")
                subtitle: page.g.present
                    ? page.g.name + "   ·   " + qsTr("driver %1").arg(page.g.driver + (page.g.driverVersion ? " " + page.g.driverVersion : ""))
                    : qsTr("No graphics adapter found")
            }
            ComboBox {
                visible: page.gpus.length > 1
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: 280
                model: page.gpus.map(x => x.name + (x.integrated ? "  (" + qsTr("integrated") + ")" : ""))
                currentIndex: Sys.gpuIndex
                onActivated: (i) => Sys.gpuIndex = i
            }
        }

        Card {
            visible: !!page.g.present
            Layout.fillWidth: true
            title: qsTr("Busiest engine")
            subtitle: qsTr("the highest of the engines below")
            GraphBox {
                Layout.fillWidth: true
                Layout.preferredHeight: 170
                source: page.g.historyKey || ""
                color: Theme.gpu
                maxValue: 100
                lineWidth: 2
            }
            Flow {
                Layout.fillWidth: true
                spacing: 32
                Stat { label: qsTr("Busy"); value: (page.g.busy || 0).toFixed(0) + " %"; sample: "100 %"; accent: Theme.gpu; valueSize: 22 }
                Stat { label: qsTr("Clock"); value: Sys.formatMhz(page.g.curMhz); sample: "8.88 GHz"; valueSize: 22 }
                Stat { label: qsTr("Max clock"); value: Sys.formatMhz(page.g.maxMhz); sample: "8.88 GHz"; valueSize: 22 }
                Stat {
                    visible: page.g.memMhz > 0
                    label: qsTr("Memory clock")
                    value: Sys.formatMhz(page.g.memMhz)
                    sample: "88.88 GHz"
                    valueSize: 22
                }
                Stat {
                    visible: page.g.tempC >= 0
                    label: qsTr("Temperature")
                    value: (page.g.tempC || 0).toFixed(0) + " °C"
                    sample: "100 °C"
                    valueSize: 22
                }
                Stat {
                    visible: !!page.g.powerLabel
                    label: page.g.powerLabel || ""
                    value: page.g.powerW >= 0
                        ? page.g.powerW.toFixed(1) + " W" + (page.g.powerLimitW > 0 ? " / " + page.g.powerLimitW.toFixed(0) + " W" : "")
                        : qsTr("unlock to view")
                    sample: page.g.powerLimitW > 0 ? "888.8 W / " + page.g.powerLimitW.toFixed(0) + " W" : "888.8 W"
                    valueSize: 22
                }
                Stat {
                    visible: page.g.fanPct >= 0
                    label: qsTr("Fan")
                    value: (page.g.fanPct || 0).toFixed(0) + " %"
                    sample: "100 %"
                    valueSize: 22
                }
            }
            // Fixed details on a line of their own, under Busy, so they never
            // move between the end of the row above and the next line
            Stat { label: qsTr("PCI slot"); value: page.g.slot || "–"; valueSize: 22 }
        }

        Card {
            visible: page.g.memTotal > 0
            Layout.fillWidth: true
            title: qsTr("Video memory")
            subtitle: Sys.formatBytes(page.g.memUsed) + " / " + Sys.formatBytes(page.g.memTotal)
            UsageBar {
                Layout.fillWidth: true
                implicitHeight: 12
                value: page.g.memTotal > 0 ? page.g.memUsed / page.g.memTotal : 0
                barColor: Theme.gpu
            }
            Label {
                visible: page.g.memUtil >= 0
                text: qsTr("Memory controller load %1 %").arg((page.g.memUtil || 0).toFixed(0))
                color: Theme.muted
            }
        }

        Card {
            visible: !!page.g.present
            Layout.fillWidth: true
            title: qsTr("Engines")
            subtitle: page.g.driver === "nvidia"
                ? qsTr("Load per hardware engine: graphics / compute, video encode and video decode")
                : qsTr("Load per hardware engine: 3D, video decode/encode, video enhance and copy")
            Repeater {
                model: (page.g.engines || []).length
                delegate: RowLayout {
                    required property int index
                    readonly property var e: (page.g.engines || [])[index] || ({ util: 0, historyKey: "" })
                    Layout.fillWidth: true
                    spacing: 14
                    Label { text: e.label || e.name || ""; Layout.preferredWidth: 190; font.weight: Font.DemiBold }
                    UsageBar { Layout.fillWidth: true; value: (e.util || 0) / 100; barColor: Theme.gpu; implicitHeight: 10 }
                    Label { text: (e.util || 0).toFixed(0) + " %"; Layout.preferredWidth: 48; horizontalAlignment: Text.AlignRight }
                    SparkGraph {
                        Layout.preferredWidth: 220
                        Layout.preferredHeight: 34
                        source: e.historyKey || ""
                        color: Theme.gpu
                        maxValue: 100
                        capacity: 60
                        gridColor: Theme.grid
                        lineWidth: 1.2
                    }
                }
            }
            Label {
                visible: (page.g.engines || []).length === 0
                text: page.g.driver === "nvidia"
                    ? qsTr("Could not load NVML (libnvidia-ml.so.1), which comes with the NVIDIA driver. Without it the NVIDIA driver reports no load.")
                    : qsTr("No engine data yet. It appears once a program uses the GPU.")
                color: Theme.muted
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
        }

        Card {
            visible: !!page.g.present
            Layout.fillWidth: true
            title: qsTr("Programs using the GPU")
            subtitle: (page.g.processes || []).length + ""
            Label {
                visible: !Sys.privileged && !page.g.allProcsVisible
                text: qsTr("Only your own programs are shown. Unlock all processes to include system services and other users' programs.")
                color: Theme.muted
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            RowLayout {
                visible: (page.g.processes || []).length > 0
                Layout.fillWidth: true
                Label { text: qsTr("Name"); color: Theme.muted; Layout.fillWidth: true }
                Label { text: qsTr("PID"); color: Theme.muted; Layout.preferredWidth: 70; horizontalAlignment: Text.AlignRight }
                Label { text: qsTr("User"); color: Theme.muted; Layout.preferredWidth: 110 }
                Label {
                    visible: !!page.g.processMemory
                    text: qsTr("Video memory"); color: Theme.muted
                    Layout.preferredWidth: 100; horizontalAlignment: Text.AlignRight
                }
                Label { text: qsTr("Load"); color: Theme.muted; Layout.preferredWidth: 70; horizontalAlignment: Text.AlignRight }
            }
            Repeater {
                model: (page.g.processes || []).length
                delegate: RowLayout {
                    required property int index
                    readonly property var p: (page.g.processes || [])[index] || ({})
                    Layout.fillWidth: true
                    Label { text: p.name || ""; Layout.fillWidth: true; elide: Text.ElideRight }
                    Label { text: p.pid || ""; color: Theme.muted; Layout.preferredWidth: 70; horizontalAlignment: Text.AlignRight }
                    Label { text: p.user || ""; color: Theme.muted; Layout.preferredWidth: 110; elide: Text.ElideRight }
                    Label {
                        visible: !!page.g.processMemory
                        text: p.mem >= 0 ? Sys.formatBytes(p.mem) : "–"
                        color: Theme.muted
                        Layout.preferredWidth: 100; horizontalAlignment: Text.AlignRight
                    }
                    Label { text: (p.gpu || 0).toFixed(1) + " %"; Layout.preferredWidth: 70; horizontalAlignment: Text.AlignRight; font.weight: Font.DemiBold }
                }
            }
            Label {
                visible: (page.g.processes || []).length === 0
                text: qsTr("No programs are using this GPU right now.")
                color: Theme.muted
            }
        }

        Card {
            visible: !page.g.present
            Layout.fillWidth: true
            title: qsTr("No GPU found")
            Label {
                text: qsTr("Sysquill looks for graphics cards in /sys/class/drm. Intel, AMD, NVIDIA and other kernel-driver GPUs are supported.")
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
        }
    }
}
