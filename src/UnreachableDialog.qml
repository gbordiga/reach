import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "unreachableDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    Overlay.modal: Rectangle { color: theme.light ? Qt.rgba(0, 0, 0, 0.30) : Qt.rgba(0, 0, 0, 0.58) }
    padding: 22
    Material.roundedScale: theme.radius
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection || theme.foreground
        border.width: 1
        radius: theme.radius
    }

    property string hostId: ""
    property string hostName: ""
    property string protocol: "web"
    property string targetDisplay: ""
    property string reasonText: ""
    property bool isErrorOnly: false

    signal editHostRequested(string id)

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property bool isWebProto: protocol === "web"
    readonly property bool missingTool: isErrorOnly && backend.availableTools[protocol] === false
    readonly property string installPkg: backend.installPackageForProtocol(protocol)
    readonly property color borderColor: theme.colors.selection || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.16)
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.68 : 0.66)
    readonly property color dangerColor: theme.colors.red || "#e0265c"

    title: isErrorOnly ? qsTr("Connection failed") : qsTr("Host unreachable")

    function openUnreachable(id, name, proto, target, reason) {
        hostId = id || ""
        hostName = name || ""
        protocol = proto || "web"
        targetDisplay = target || ""
        reasonText = reason || ""
        isErrorOnly = false
        open()
    }

    function openLaunchError(id, name, proto, reason) {
        hostId = id || ""
        hostName = name || ""
        protocol = proto || "rdp"
        targetDisplay = ""
        reasonText = reason || ""
        isErrorOnly = true
        open()
    }

    contentItem: Item {
        implicitWidth: 490
        implicitHeight: unreachCol.implicitHeight + 6
        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: unreachCol
            anchors.left: parent.left
            anchors.right: parent.right
            y: 2
            spacing: 12

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: cardRow.implicitHeight + 18
                radius: Math.min(6, theme.radius)
                color: Qt.rgba(dlg.dangerColor.r, dlg.dangerColor.g, dlg.dangerColor.b, 0.10)
                border.width: 1
                border.color: Qt.rgba(dlg.dangerColor.r, dlg.dangerColor.g, dlg.dangerColor.b, 0.38)

                RowLayout {
                    id: cardRow
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 10

                    ProtocolBadge { protocol: dlg.protocol }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Label {
                            Layout.fillWidth: true
                            text: dlg.hostName
                            font.pixelSize: theme.fontPx(12)
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: dlg.targetDisplay !== ""
                            text: dlg.targetDisplay
                            font.family: theme.monoFont
                            font.pixelSize: theme.fontPx(11)
                            color: dlg.mutedColor
                            elide: Text.ElideRight
                        }
                    }

                    IconGlyph { name: "alert"; size: 16; color: dlg.dangerColor }
                }
            }

            TextEdit {
                Layout.fillWidth: true
                readOnly: true
                selectByMouse: true
                activeFocusOnTab: false
                wrapMode: TextEdit.Wrap
                font.pixelSize: theme.fontPx(12)
                color: theme.foreground
                selectionColor: theme.colors.selection || theme.accent
                selectedTextColor: theme.foreground
                text: dlg.reasonText
            }

            Label {
                Layout.fillWidth: true
                visible: !dlg.isErrorOnly
                wrapMode: Text.Wrap
                font.pixelSize: theme.fontPx(11)
                color: dlg.mutedColor
                text: dlg.isWebProto
                    ? qsTr("Uplink skipped opening a blank browser window while this host is offline. Check your network or VPN connection.")
                    : qsTr("Verify that you are connected to the right network or VPN before launching the client.")
            }
        }
    }

    footer: Control {
        leftPadding: 22
        rightPadding: 22
        topPadding: 10
        bottomPadding: 18
        contentItem: RowLayout {
            spacing: 8
            LayoutMirroring.enabled: dlg.rightToLeft
            LayoutMirroring.childrenInherit: true

            Button {
                id: editBtn
                visible: !dlg.missingTool
                text: qsTr("Edit host")
                flat: true
                implicitHeight: 36
                topInset: 0
                bottomInset: 0
                verticalPadding: 0
                leftPadding: 12
                rightPadding: 12
                Material.roundedScale: theme.radius
                onClicked: {
                    const id = dlg.hostId
                    dlg.close()
                    dlg.editHostRequested(id)
                }
                contentItem: Label {
                    text: editBtn.text
                    font.pixelSize: theme.fontPx(12)
                    color: dlg.mutedColor
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            Item { Layout.fillWidth: true }

            Button {
                id: closeBtn
                text: qsTr("Close")
                flat: true
                implicitHeight: 36
                topInset: 0
                bottomInset: 0
                verticalPadding: 0
                leftPadding: 14
                rightPadding: 14
                Material.roundedScale: theme.radius
                onClicked: dlg.close()
                contentItem: Label {
                    text: closeBtn.text
                    font.pixelSize: theme.fontPx(12)
                    color: theme.foreground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            Button {
                id: forceBtn
                objectName: "openAnywayButton"
                visible: !dlg.isErrorOnly
                text: qsTr("Open anyway")
                implicitHeight: 36
                topInset: 0
                bottomInset: 0
                verticalPadding: 0
                leftPadding: 14
                rightPadding: 14
                Material.roundedScale: theme.radius
                onClicked: {
                    const id = dlg.hostId
                    dlg.close()
                    backend.connectById(id, true)
                }
                background: Rectangle {
                    color: "transparent"
                    border.width: 1
                    border.color: dlg.borderColor
                    radius: Math.min(6, theme.radius)
                    opacity: forceBtn.down ? 0.7 : 1.0
                }
                contentItem: Label {
                    text: forceBtn.text
                    font.pixelSize: theme.fontPx(12)
                    color: theme.foreground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            Button {
                id: retryBtn
                objectName: "retryConnectButton"
                visible: !dlg.missingTool || dlg.installPkg === ""
                text: qsTr("Retry")
                implicitHeight: 36
                topInset: 0
                bottomInset: 0
                verticalPadding: 0
                leftPadding: 16
                rightPadding: 16
                Material.roundedScale: theme.radius
                onClicked: {
                    const id = dlg.hostId
                    dlg.close()
                    backend.connectById(id, false)
                }
                background: Rectangle {
                    color: theme.accent
                    radius: Math.min(6, theme.radius)
                    opacity: !retryBtn.enabled ? 0.45 : (retryBtn.down ? 0.84 : (retryBtn.hovered ? 0.92 : 1.0))
                }
                contentItem: Label {
                    text: retryBtn.text
                    font.pixelSize: theme.fontPx(12)
                    font.bold: true
                    color: theme.accentForeground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            Button {
                id: installBtn
                objectName: "installClientButton"
                visible: dlg.missingTool && dlg.installPkg !== ""
                text: qsTr("Install %1").arg(dlg.installPkg)
                implicitHeight: 36
                topInset: 0
                bottomInset: 0
                verticalPadding: 0
                leftPadding: 16
                rightPadding: 16
                Material.roundedScale: theme.radius
                onClicked: {
                    const proto = dlg.protocol
                    dlg.close()
                    backend.installClientForProtocol(proto)
                }
                background: Rectangle {
                    color: theme.accent
                    radius: Math.min(6, theme.radius)
                    opacity: installBtn.down ? 0.84 : (installBtn.hovered ? 0.92 : 1.0)
                }
                contentItem: RowLayout {
                    spacing: 6
                    IconGlyph { name: "download"; size: 13; color: theme.accentForeground }
                    Label {
                        text: installBtn.text
                        font.pixelSize: theme.fontPx(12)
                        font.bold: true
                        color: theme.accentForeground
                    }
                }
            }
        }
    }
}
