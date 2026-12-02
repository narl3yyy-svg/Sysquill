import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import SysquillUi

Item {
    id: page
    property bool active: false
    // "g:<app>" for an application, "p:<pid>" for a process
    property string selectedId: ""
    readonly property int selectedPid: selectedId.startsWith("p:") ? parseInt(selectedId.slice(2)) : -1
    readonly property bool selectedApp: selectedId.startsWith("g:")
    readonly property var proc: Sys.processes
    readonly property var apps: Sys.apps
    property alias grouped: groupBox.checked

    Settings {
        category: "processes"
        property alias groupByApp: groupBox.checked
    }

    // Only the list on screen keeps sorting and grouping on every update
    Binding { target: page.proc; property: "live"; value: page.active && !page.grouped }
    Binding { target: page.apps; property: "live"; value: page.active && page.grouped }

    // Column widths: everything fixed except the command line, which takes the rest
    readonly property var fixedWidths: [260, 70, 104, 76, 92, 100, 100, 66, 70, 92]
    function colWidth(c) {
        if (c < fixedWidths.length) return fixedWidths[c]
        let sum = 0
        for (let i = 0; i < fixedWidths.length; ++i) sum += fixedWidths[i]
        return Math.max(180, table.width - sum)
    }

    function askEnd(force) {
        if (selectedId === "") return
        confirm.force = force
        if (selectedApp) {
            confirm.pids = apps.pidsOf(selectedId)
            confirm.pid = -1
            confirm.name = apps.nameOf(selectedId)
            confirm.user = apps.userOf(selectedId)
        } else {
            confirm.pids = [selectedPid]
            confirm.pid = selectedPid
            confirm.name = proc.nameOfPid(selectedPid)
            confirm.user = proc.userOfPid(selectedPid)
        }
        if (confirm.pids.length === 0) return
        confirm.open()
    }

    Shortcut {
        sequence: StandardKey.Delete
        enabled: page.active && page.selectedId !== ""
        onActivated: page.askEnd(false)
    }
    Shortcut {
        sequences: [StandardKey.Find]
        enabled: page.active
        onActivated: search.forceActiveFocus()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            PageHeader {
                title: qsTr("Processes")
                subtitle: page.grouped
                          ? qsTr("%1 apps · %2 of %3 processes").arg(page.apps.appCount).arg(page.apps.processCount).arg(Sys.procCount)
                          : qsTr("%1 of %2 processes").arg(page.proc.count).arg(Sys.procCount)
            }
            TextField {
                id: search
                placeholderText: qsTr("Search name, command, user or PID…")
                Layout.preferredWidth: 320
                onTextChanged: page.proc.filterText = text
                Keys.onEscapePressed: text = ""
            }
            CheckBox {
                id: groupBox
                text: qsTr("Group by app")
                checked: true
            }
            CheckBox {
                text: qsTr("Kernel threads")
                checked: page.proc.showKernel
                onToggled: page.proc.showKernel = checked
            }
            Button {
                text: page.selectedApp ? qsTr("End app") : qsTr("End process")
                icon.name: "process-stop"
                enabled: page.selectedId !== ""
                onClicked: page.askEnd(false)
            }
            Button {
                text: qsTr("Force kill")
                icon.name: "edit-delete"
                enabled: page.selectedId !== ""
                onClicked: page.askEnd(true)
            }
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.muted
            text: qsTr("CPU is a share of the whole machine.")
                  + (Sys.privileged ? "" : " " + qsTr("Disk and GPU columns show “–” for processes owned by other users. Click “Unlock all processes” at the top to see everything."))
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: Theme.card
            radius: 8
            border.width: 1
            border.color: Theme.border
            clip: true

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 1
                spacing: 0

                // Header row (click to sort)
                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 34
                    clip: true
                    Rectangle { anchors.fill: parent; color: Theme.subtle }
                    Row {
                        x: -table.contentX
                        height: parent.height
                        Repeater {
                            model: page.proc.columns
                            delegate: Rectangle {
                                id: hdr
                                required property int index
                                width: page.colWidth(index)
                                height: parent.height
                                color: hdrMouse.containsMouse ? Theme.subtle : "transparent"
                                readonly property bool sorted: page.proc.sortColumnIndex === index
                                Label {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    verticalAlignment: Text.AlignVCenter
                                    horizontalAlignment: page.proc.columnNumeric(hdr.index) ? Text.AlignRight : Text.AlignLeft
                                    text: page.proc.columnTitle(hdr.index) + (hdr.sorted ? (page.proc.descending ? "  ▾" : "  ▴") : "")
                                    font.weight: Font.DemiBold
                                    color: hdr.sorted ? Theme.accent : Theme.text
                                    elide: Text.ElideRight
                                }
                                Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.border }
                                MouseArea {
                                    id: hdrMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: page.proc.sortBy(hdr.index)
                                }
                            }
                        }
                    }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.border }
                }

                TableView {
                    id: table
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: page.grouped ? page.apps : page.proc
                    boundsBehavior: Flickable.StopAtBounds
                    reuseItems: true
                    columnWidthProvider: (c) => page.colWidth(c)
                    onWidthChanged: forceLayout()
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                    ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }

                    delegate: Rectangle {
                        id: cell
                        required property int row
                        required property int column
                        required property string display
                        required property int pid
                        required property real heat
                        required property bool numeric
                        required property string rowId
                        required property bool isGroup
                        required property int depth
                        required property bool expanded
                        required property string iconName
                        implicitHeight: 28
                        readonly property bool isSel: rowId === page.selectedId
                        readonly property bool nameCell: column === 0
                        color: isSel ? Theme.accent
                             : heat > 0.01 ? Qt.rgba(0.96, 0.65, 0.14, 0.10 + heat * 0.35)
                             : (row % 2 ? Theme.subtle : "transparent")
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10 + (cell.nameCell ? cell.depth * 22 : 0)
                            anchors.rightMargin: 10
                            spacing: 6
                            // Expand arrow; plain processes at the top level keep the space so names line up
                            Label {
                                visible: cell.nameCell && page.grouped && cell.depth === 0
                                Layout.preferredWidth: 12
                                text: cell.isGroup ? (cell.expanded ? "▾" : "▸") : ""
                                color: cell.isSel ? Theme.accentText : Theme.muted
                                MouseArea {
                                    anchors.fill: parent
                                    anchors.margins: -6
                                    enabled: cell.isGroup
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: page.apps.toggle(cell.rowId)
                                }
                            }
                            Image {
                                visible: cell.nameCell && cell.depth === 0
                                Layout.preferredWidth: 18
                                Layout.preferredHeight: 18
                                sourceSize: Qt.size(18, 18)
                                source: visible && cell.iconName !== "" ? "image://icon/" + cell.iconName : ""
                                asynchronous: true
                                cache: true
                            }
                            Label {
                                Layout.fillWidth: true
                                verticalAlignment: Text.AlignVCenter
                                horizontalAlignment: cell.numeric ? Text.AlignRight : Text.AlignLeft
                                text: cell.display
                                elide: cell.column === 10 ? Text.ElideMiddle : Text.ElideRight
                                color: cell.isSel ? Theme.accentText : (cell.column === 10 ? Theme.muted : Theme.text)
                                font.weight: cell.nameCell && cell.depth === 0 ? Font.DemiBold : Font.Normal
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            z: -1
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: (mouse) => {
                                page.selectedId = cell.rowId
                                if (mouse.button === Qt.RightButton) menu.popup()
                            }
                            onDoubleClicked: if (cell.isGroup) page.apps.toggle(cell.rowId)
                        }
                    }
                }
            }
        }
    }

    Menu {
        id: menu
        MenuItem { text: page.selectedApp ? qsTr("End app") : qsTr("End process"); icon.name: "process-stop"; onTriggered: page.askEnd(false) }
        MenuItem { text: qsTr("Force kill"); icon.name: "edit-delete"; onTriggered: page.askEnd(true) }
    }

    Dialog {
        id: confirm
        property bool force: false
        property int pid: -1
        property var pids: []
        property string name
        property string user
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: 460
        title: force ? qsTr("Force kill “%1”?").arg(name) : qsTr("End “%1”?").arg(name)
        standardButtons: Dialog.Yes | Dialog.Cancel
        Label {
            width: parent.width
            wrapMode: Text.WordWrap
            text: (confirm.pid < 0
                   ? (confirm.force
                      ? qsTr("All %1 processes of the app will be stopped immediately. Unsaved work in it will be lost.")
                      : qsTr("All %1 processes of the app will be asked to close.")).arg(confirm.pids.length)
                   : (confirm.force
                      ? qsTr("The process (PID %1, user %2) will be stopped immediately. Unsaved work in it will be lost.")
                      : qsTr("The process (PID %1, user %2) will be asked to close.")).arg(confirm.pid).arg(confirm.user))
                  + (confirm.user !== "" && !Sys.privileged ? "\n\n" + qsTr("If it belongs to another user you will be asked for your password.") : "")
        }
        onAccepted: {
            if (confirm.pid < 0)
                Sys.endProcesses(confirm.pids, confirm.force)
            else if (confirm.force)
                Sys.killProcess(confirm.pid)
            else
                Sys.endProcess(confirm.pid)
        }
    }
}
