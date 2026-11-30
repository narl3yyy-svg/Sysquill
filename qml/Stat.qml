import QtQuick
import SysquillUi
import QtQuick.Controls
import QtQuick.Layouts

// A small label over a big value. The value's width never shrinks: it keeps
// room for `sample` (the widest value expected, e.g. "8.88 GHz") and for the
// widest value shown so far, so a row of stats in a Flow doesn't reflow and
// jump every time a number gets shorter or longer.
ColumnLayout {
    id: stat
    property string label
    property string value
    property string sample: ""
    property color accent: Theme.text
    property int valueSize: 17
    property real widest: 0
    spacing: 1

    Label {
        text: stat.label
        color: Theme.muted
        font.pixelSize: 12
    }
    Label {
        id: valueLabel
        text: stat.value
        color: stat.accent
        font.pixelSize: stat.valueSize
        font.weight: Font.DemiBold
        Layout.minimumWidth: Math.ceil(Math.max(sampleMetrics.advanceWidth, stat.widest))
        onImplicitWidthChanged: if (implicitWidth > stat.widest) stat.widest = implicitWidth
    }
    TextMetrics {
        id: sampleMetrics
        font: valueLabel.font
        text: stat.sample
    }
}
