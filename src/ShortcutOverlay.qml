import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: help
    objectName: "help"
    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: theme.spacePx(24)
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection || theme.foreground
        border.width: 1
        radius: theme.radius
    }

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft

    ColumnLayout {
        spacing: theme.spacePx(14)
        LayoutMirroring.enabled: help.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            Layout.fillWidth: true
            spacing: theme.spacePx(12)

            Label {
                Layout.fillWidth: true
                text: qsTr("Keyboard shortcuts")
                font.pixelSize: theme.fontPx(16)
                font.bold: true
            }

            Label {
                text: "v" + Qt.application.version
                font.family: theme.monoFont
                font.pixelSize: theme.fontPx(11)
                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.62)
            }
        }

        ColumnLayout {
            spacing: theme.spacePx(7)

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
                    { keys: "1 – 5", action: qsTr("Filter by protocol") },
                    { keys: "Ctrl+Z / Ctrl+Shift+Z", action: qsTr("Undo / Redo") },
                    { keys: "Ctrl+,", action: qsTr("Settings") },
                    { keys: "?  or  F1", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Escape", action: qsTr("Close dialog or clear search") },
                    { keys: "Q  or  Ctrl+Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: theme.spacePx(20)

                    Label {
                        Layout.preferredWidth: theme.spacePx(176)
                        text: modelData.keys
                        color: theme.accent
                        font.family: theme.monoFont
                        font.bold: true
                        font.pixelSize: theme.fontPx(11)
                    }
                    Label {
                        Layout.fillWidth: true
                        text: modelData.action
                        font.pixelSize: theme.fontPx(12)
                    }
                }
            }
        }
    }
}
