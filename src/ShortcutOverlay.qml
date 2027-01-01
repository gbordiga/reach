import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: help
    objectName: "help"
    anchors.centerIn: Overlay.overlay
    modal: true
    Overlay.modal: Rectangle { color: theme.light ? Qt.rgba(0, 0, 0, 0.30) : Qt.rgba(0, 0, 0, 0.58) }
    focus: true
    padding: 0
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.28)
        border.width: 1
        radius: theme.radius
    }

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color dividerColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, Qt.platform.os === "windows" ? (theme.light ? 0.07 : 0.08) : 0.12)
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.65 : 0.60)
    readonly property color keyBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.055 : 0.08)
    readonly property color keyBorder: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.14 : 0.18)

    component ShortcutGroup: ColumnLayout {
        id: grp
        property string groupTitle: ""
        property var items: []

        Layout.fillWidth: true
        Layout.alignment: Qt.AlignTop
        spacing: theme.spacePx(6)

        Label {
            text: grp.groupTitle
            font.pixelSize: theme.fontPx(10)
            font.bold: true
            font.letterSpacing: 0.9
            color: help.mutedColor
            Layout.bottomMargin: theme.spacePx(2)
        }

        Repeater {
            model: grp.items
            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: theme.spacePx(12)

                Rectangle {
                    Layout.alignment: Qt.AlignVCenter
                    implicitWidth: Math.min(theme.spacePx(156), keyLbl.implicitWidth + theme.spacePx(12))
                    implicitHeight: Math.max(theme.spacePx(22), keyLbl.implicitHeight + 6)
                    radius: Math.min(4, theme.radius)
                    color: help.keyBg
                    border.width: 1
                    border.color: help.keyBorder

                    Label {
                        id: keyLbl
                        anchors.centerIn: parent
                        text: modelData.keys
                        color: theme.accent
                        font.family: theme.monoFont
                        font.bold: true
                        font.pixelSize: theme.fontPx(10)
                    }
                }

                Label {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    text: modelData.action
                    font.pixelSize: theme.fontPx(12)
                    color: theme.foreground
                    wrapMode: Text.WordWrap
                }
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: 0
        implicitWidth: Overlay.overlay ? Math.min(theme.spacePx(760), Math.max(theme.spacePx(560), Overlay.overlay.width - 48)) : theme.spacePx(740)
        LayoutMirroring.enabled: help.rightToLeft
        LayoutMirroring.childrenInherit: true

        // Header
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: theme.spacePx(22)
            Layout.rightMargin: theme.spacePx(18)
            Layout.topMargin: theme.spacePx(16)
            Layout.bottomMargin: theme.spacePx(13)
            spacing: theme.spacePx(12)

            Label {
                Layout.fillWidth: true
                text: qsTr("Keyboard shortcuts")
                font.pixelSize: theme.fontPx(15)
                font.bold: true
            }

            Label {
                text: "v" + Qt.application.version
                font.family: theme.monoFont
                font.pixelSize: theme.fontPx(11)
                color: help.mutedColor
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: help.dividerColor
        }

        // Two-column categorized body
        GridLayout {
            Layout.fillWidth: true
            Layout.margins: theme.spacePx(22)
            columns: 2
            columnSpacing: theme.spacePx(28)
            rowSpacing: theme.spacePx(18)

            ShortcutGroup {
                groupTitle: qsTr("NAVIGATION")
                items: [
                    { keys: "↑ / ↓ / J / K", action: qsTr("Move selection") },
                    { keys: "/ · Ctrl+F", action: qsTr("Search current view") },
                    { keys: "V", action: qsTr("Switch Hosts / Credentials") },
                    { keys: "1 – 5", action: qsTr("Filter by protocol") },
                    { keys: "Esc", action: qsTr("Close dialog or clear search") }
                ]
            }

            ShortcutGroup {
                groupTitle: qsTr("ACTIONS")
                items: [
                    { keys: "Return / Space", action: qsTr("Connect to selected host") },
                    { keys: "N / Ctrl+N", action: qsTr("New host or credential") },
                    { keys: "E / Ctrl+E", action: qsTr("Edit selected item") },
                    { keys: "P / Shift+P", action: qsTr("Check selected / visible hosts") },
                    { keys: "F", action: qsTr("Toggle favorite") },
                    { keys: "C", action: qsTr("Copy target or SSH command") },
                    { keys: "D", action: qsTr("Duplicate selected item") },
                    { keys: "Delete", action: qsTr("Delete selected item") },
                    { keys: "Ctrl+Z / Ctrl+Shift+Z", action: qsTr("Undo / Redo") }
                ]
            }

            ShortcutGroup {
                groupTitle: qsTr("APP & WINDOW")
                items: [
                    { keys: "I / Ctrl+I", action: qsTr("Import (JSON, SSH config, .rtsz)") },
                    { keys: "Ctrl+Shift+D", action: qsTr("Discover hosts on local network") },
                    { keys: "Ctrl+Shift+E", action: qsTr("Export (JSON or SSH config)") },
                    { keys: "Ctrl+,", action: qsTr("Settings") },
                    { keys: "? / F1 / Ctrl+?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q / Ctrl+Q / Ctrl+W", action: qsTr("Quit") }
                ]
            }

            ShortcutGroup {
                groupTitle: qsTr("SETTINGS & VIEWERS")
                items: [
                    { keys: "Ctrl+1 – 5", action: qsTr("Switch settings category") },
                    { keys: "Ctrl+S", action: qsTr("Save settings") },
                    { keys: "F11", action: qsTr("Toggle viewer fullscreen") },
                    { keys: "Ctrl+Shift+W", action: qsTr("Close RDP / VNC viewer") }
                ]
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: help.dividerColor
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: theme.spacePx(22)
            Layout.rightMargin: theme.spacePx(22)
            Layout.topMargin: theme.spacePx(10)
            Layout.bottomMargin: theme.spacePx(12)

            Label {
                Layout.fillWidth: true
                text: qsTr("Single-key shortcuts pause automatically while typing in a field.")
                font.pixelSize: theme.fontPx(11)
                color: help.mutedColor
                wrapMode: Text.WordWrap
            }
        }
    }
}
