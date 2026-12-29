import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Popup {
    id: popup
    objectName: "importExportPopup"
    anchors.centerIn: Overlay.overlay
    width: 460
    modal: true
    Overlay.modal: Rectangle { color: theme.light ? Qt.rgba(0, 0, 0, 0.30) : Qt.rgba(0, 0, 0, 0.58) }
    focus: true
    padding: 20
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection || theme.foreground
        border.width: 1
        radius: theme.radius
    }

    property bool isExport: false
    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft

    function openImport() {
        isExport = false
        open()
    }

    function openExport() {
        isExport = true
        open()
    }

    readonly property var choices: isExport ? [
        {
            fmt: "json",
            icon: "file",
            title: qsTr("Uplink Workspace (.json)"),
            subtitle: qsTr("Open standard v2 JSON with hosts, groups, and credential links (no secrets).")
        },
        {
            fmt: "ssh",
            icon: "server",
            title: qsTr("OpenSSH Config"),
            subtitle: qsTr("Portable Host blocks for your ~/.ssh/config file.")
        }
    ] : [
        {
            fmt: "json",
            icon: "file",
            title: qsTr("Uplink Workspace (.json)"),
            subtitle: qsTr("Primary open format: restores hosts, groups, and centralized credentials.")
        },
        {
            fmt: "ssh",
            icon: "server",
            title: qsTr("OpenSSH Config (~/.ssh/config)"),
            subtitle: qsTr("Import SSH hosts, users, ports, identity files, and ProxyJump rules.")
        },
        {
            fmt: "rtsz",
            icon: "download",
            title: qsTr("Royal TS XML (.rtsz) — optional"),
            subtitle: qsTr("Import folders and hosts from unencrypted .rtsz XML. Stored secrets are skipped.")
        }
    ]

    ColumnLayout {
        width: popup.availableWidth
        spacing: 12
        LayoutMirroring.enabled: popup.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: popup.isExport ? qsTr("Export workspace") : qsTr("Import connections")
                font.pixelSize: theme.fontPx(15)
                font.bold: true
            }
            Button {
                flat: true
                implicitWidth: 30
                implicitHeight: 30
                padding: 0
                topInset: 0
                bottomInset: 0
                Material.roundedScale: theme.radius
                Accessible.name: qsTr("Close")
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Close")
                onClicked: popup.close()
                contentItem: Item {
                    IconGlyph {
                        anchors.centerIn: parent
                        name: "x"
                        size: 14
                        color: theme.foreground
                    }
                }
            }
        }

        Repeater {
            model: popup.choices
            delegate: Rectangle {
                id: choiceCard
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: row.implicitHeight + 20
                radius: Math.min(6, theme.radius)
                activeFocusOnTab: true
                Accessible.role: Accessible.Button
                Accessible.name: modelData.title
                function activate() {
                    popup.close()
                    if (popup.isExport)
                        backend.openExportPicker(modelData.fmt)
                    else
                        backend.openImportPicker(modelData.fmt)
                }
                Keys.onReturnPressed: function(ev) { ev.accepted = true; choiceCard.activate() }
                Keys.onSpacePressed: function(ev) { ev.accepted = true; choiceCard.activate() }
                color: choiceMouse.containsMouse
                    ? (theme.colors.selection || theme.background)
                    : (theme.colors.lighter_background || theme.background)
                border.width: choiceCard.activeFocus ? 1.5 : 1
                border.color: (choiceMouse.containsMouse || choiceCard.activeFocus)
                    ? theme.accent
                    : (theme.colors.selection || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.16))

                RowLayout {
                    id: row
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 12

                    Rectangle {
                        Layout.preferredWidth: 32
                        Layout.preferredHeight: 32
                        radius: Math.min(4, theme.radius)
                        color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)

                        IconGlyph {
                            anchors.centerIn: parent
                            name: modelData.icon
size: 16
                            color: theme.accent
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Label {
                            Layout.fillWidth: true
                            text: modelData.title
                            font.pixelSize: theme.fontPx(12)
                            font.bold: true
                            wrapMode: Text.Wrap
                        }
                        Label {
                            Layout.fillWidth: true
                            text: modelData.subtitle
                            font.pixelSize: theme.fontPx(11)
                            color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.66)
                            wrapMode: Text.Wrap
                        }
                    }
                }

                MouseArea {
                    id: choiceMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        popup.close()
                        if (popup.isExport)
                            backend.openExportPicker(modelData.fmt)
                        else
                            backend.openImportPicker(modelData.fmt)
                    }
                }
            }
        }
    }
}
