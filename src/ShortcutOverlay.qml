import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: help
    objectName: "help"
    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: 24
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection || theme.foreground
        border.width: 1
        radius: theme.radius
    }

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft

    ColumnLayout {
        spacing: 14
        LayoutMirroring.enabled: help.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Label {
                Layout.fillWidth: true
                text: qsTr("Keyboard shortcuts")
                font.pixelSize: 16
                font.bold: true
            }

            Label {
                text: "v" + Qt.application.version
                font.pixelSize: 11
                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.62)
            }
        }

        ColumnLayout {
            spacing: 7

            Repeater {
                model: [
                    { keys: "Return / Space", action: qsTr("Connect to selected host") },
                    { keys: "↑ / ↓  or  J / K", action: qsTr("Move selection") },
                    { keys: "V", action: qsTr("Switch Hosts / Credentials") },
                    { keys: "/  or  Ctrl+F", action: qsTr("Search current view") },
                    { keys: "N  or  Ctrl+N", action: qsTr("New host or credential") },
                    { keys: "E  or  Ctrl+E", action: qsTr("Edit selected item") },
                    { keys: "I  or  Ctrl+I", action: qsTr("Import (JSON, SSH config, .rtsz)") },
                    { keys: "Ctrl+Shift+E", action: qsTr("Export (JSON or SSH config)") },
                    { keys: "P / Shift+P", action: qsTr("Check selected / visible hosts") },
                    { keys: "F", action: qsTr("Toggle favorite") },
                    { keys: "C", action: qsTr("Copy target or SSH command") },
                    { keys: "D", action: qsTr("Duplicate selected item") },
                    { keys: "Delete", action: qsTr("Delete selected item") },
                    { keys: "1 – 6", action: qsTr("Filter by protocol") },
                    { keys: "Ctrl+Z / Ctrl+Shift+Z", action: qsTr("Undo / Redo") },
                    { keys: "?  or  F1", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Escape", action: qsTr("Close dialog or clear search") },
                    { keys: "Q  or  Ctrl+Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 20

                    Label {
                        Layout.preferredWidth: 168
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                        font.pixelSize: 12
                    }
                    Label {
                        Layout.fillWidth: true
                        text: modelData.action
                        font.pixelSize: 12
                    }
                }
            }
        }
    }
}
