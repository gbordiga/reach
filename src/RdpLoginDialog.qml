import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "rdpLoginDialog"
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
    property string targetDisplay: ""
    property string origUser: ""
    property string origDomain: ""
    property string credId: ""
    property string credName: ""
    property string sourceKind: "none"
    property string sourceLabel: ""
    property string errorMsg: ""
    property bool canSaveKeyring: false
    property bool showPassword: false
    property string probeState: "unknown"
    property int latencyMs: -1

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color borderColor: theme.colors.selection || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.16)
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.68 : 0.66)
    readonly property color subtleBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.05 : 0.06)
    readonly property color dangerColor: theme.colors.red || "#e0265c"

    title: qsTr("Remote desktop sign in")

    function openFor(info) {
        hostId = info.id || ""
        hostName = info.name || ""
        targetDisplay = info.displayTarget || ""
        origUser = info.username || ""
        origDomain = info.domain || ""
        credId = info.credentialId || ""
        credName = info.credentialName || ""
        sourceKind = info.sourceKind || "none"
        sourceLabel = info.sourceLabel || ""
        errorMsg = info.errorMessage || ""
        canSaveKeyring = !!info.canSaveKeyring
        probeState = info.probeState || "unknown"
        latencyMs = info.latencyMs !== undefined ? info.latencyMs : -1
        showPassword = false
        userField.text = origUser
        domainField.text = origDomain
        passField.text = ""
        saveCheck.checked = false
        open()
    }

    function submit() {
        const user = userField.text.trim()
        if (user === "") {
            userField.forceActiveFocus()
            return
        }
        const pwd = passField.text
        const dom = domainField.text.trim()
        const save = saveCheck.checked && dlg.canSaveKeyring && pwd !== ""
        passField.text = ""
        close()
        backend.submitRdpCredentials(hostId, user, dom, pwd, save)
    }

    onOpened: {
        if (userField.text.trim() === "")
            userField.forceActiveFocus()
        else
            passField.forceActiveFocus()
    }

    contentItem: Item {
        implicitWidth: 440
        implicitHeight: rdpCol.implicitHeight + 8
        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: rdpCol
            anchors.left: parent.left
            anchors.right: parent.right
            y: 4
            spacing: 12

            // Target summary banner.
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: summaryRow.implicitHeight + 20
                radius: Math.min(6, theme.radius)
                color: dlg.subtleBg
                border.width: 1
                border.color: dlg.borderColor

                RowLayout {
                    id: summaryRow
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 10

                    ProtocolBadge { protocol: "rdp" }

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
                            text: dlg.targetDisplay
                            font.family: theme.monoFont
                            font.pixelSize: theme.fontPx(11)
                            color: dlg.mutedColor
                            elide: Text.ElideRight
                        }
                    }

                    Rectangle {
                        visible: dlg.probeState === "online" || dlg.probeState === "offline"
                        implicitWidth: dlg.probeState === "online" ? (latText.implicitWidth + 10) : 24
                        implicitHeight: theme.spacePx(20)
                        radius: Math.min(4, theme.radius)
                        color: dlg.probeState === "online"
                            ? Qt.rgba((theme.colors.green || "#587539").r, (theme.colors.green || "#587539").g, (theme.colors.green || "#587539").b, 0.16)
                            : Qt.rgba(dlg.dangerColor.r, dlg.dangerColor.g, dlg.dangerColor.b, 0.16)
                        border.width: dlg.probeState === "offline" ? 1 : 0
                        border.color: Qt.rgba(dlg.dangerColor.r, dlg.dangerColor.g, dlg.dangerColor.b, 0.32)
                        Label {
                            id: latText
                            visible: dlg.probeState === "online"
                            anchors.centerIn: parent
                            font.family: theme.monoFont
                            font.pixelSize: theme.fontPx(10)
                            font.bold: true
                            color: theme.colors.green || "#587539"
                            text: {
                                const _lang = translator.language
                                return qsTr("%1 ms").arg(dlg.latencyMs.toLocaleString(Qt.locale(), 'f', 0))
                            }
                        }
                        IconGlyph {
                            visible: dlg.probeState === "offline"
                            anchors.centerIn: parent
                            name: "wifi-off"
                            size: 12
                            color: dlg.dangerColor
                        }
                    }
                }
            }

            // Authentication or keyring warning message.
            Rectangle {
                Layout.fillWidth: true
                visible: dlg.errorMsg !== ""
                implicitHeight: errRow.implicitHeight + 16
                radius: Math.min(6, theme.radius)
                color: Qt.rgba(dlg.dangerColor.r, dlg.dangerColor.g, dlg.dangerColor.b, 0.12)
                border.width: 1
                border.color: Qt.rgba(dlg.dangerColor.r, dlg.dangerColor.g, dlg.dangerColor.b, 0.45)

                RowLayout {
                    id: errRow
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 8

                    IconGlyph { name: "alert"; size: 14; color: dlg.dangerColor }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: theme.fontPx(11)
                        color: dlg.dangerColor
                        text: dlg.errorMsg
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                TextField {
                    id: userField
                    objectName: "rdpUserField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Username")
                    onAccepted: {
                        if (userField.text.trim() !== "")
                            passField.forceActiveFocus()
                    }
                }

                TextField {
                    id: domainField
                    objectName: "rdpDomainField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Domain (optional)")
                    onAccepted: passField.forceActiveFocus()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                TextField {
                    id: passField
                    objectName: "rdpPassField"
                    Layout.fillWidth: true
                    echoMode: dlg.showPassword ? TextInput.Normal : TextInput.Password
                    placeholderText: qsTr("Password")
                    onAccepted: dlg.submit()
                }

                Button {
                    id: eyeBtn
                    flat: true
                    Layout.alignment: Qt.AlignVCenter
                    implicitWidth: 38
                    implicitHeight: 38
                    topInset: 0
                    bottomInset: 0
                    padding: 0
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    Accessible.name: dlg.showPassword ? qsTr("Hide password") : qsTr("Show password")
                    ToolTip.visible: hovered
                    ToolTip.text: dlg.showPassword ? qsTr("Hide password") : qsTr("Show password")
                    onClicked: dlg.showPassword = !dlg.showPassword
                    contentItem: Item {
                        IconGlyph {
                            anchors.centerIn: parent
                            name: dlg.showPassword ? "eye-off" : "eye"
                            size: 16
                            color: dlg.mutedColor
                        }
                    }
                }
            }

            CheckBox {
                id: saveCheck
                objectName: "rdpSaveKeyringCheck"
                visible: dlg.canSaveKeyring
                enabled: passField.text !== ""
                text: (dlg.credId !== "" && userField.text.trim() === dlg.origUser && domainField.text.trim() === dlg.origDomain)
                    ? qsTr("Save password to \"%1\" (keyring)").arg(dlg.credName)
                    : qsTr("Save credentials for this host in keyring")
            }

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: theme.fontPx(11)
                color: dlg.mutedColor
                text: qsTr("Credentials are passed securely to FreeRDP without storing plaintext on disk.")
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

            Item { Layout.fillWidth: true }

            Button {
                id: rdpCancelBtn
                text: qsTr("Cancel")
                flat: true
                implicitHeight: 36
                topInset: 0
                bottomInset: 0
                verticalPadding: 0
                leftPadding: 16
                rightPadding: 16
                Material.roundedScale: theme.radius
                onClicked: dlg.close()
                contentItem: Label {
                    text: rdpCancelBtn.text
                    font.pixelSize: theme.fontPx(12)
                    color: theme.foreground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            Button {
                id: rdpConnectBtn
                objectName: "rdpConnectButton"
                text: qsTr("Connect")
                implicitHeight: 36
                topInset: 0
                bottomInset: 0
                verticalPadding: 0
                leftPadding: 18
                rightPadding: 18
                Material.roundedScale: theme.radius
                onClicked: dlg.submit()
                background: Rectangle {
                    color: theme.accent
                    radius: Math.min(6, theme.radius)
                    opacity: !rdpConnectBtn.enabled ? 0.45 : (rdpConnectBtn.down ? 0.84 : (rdpConnectBtn.hovered ? 0.92 : 1.0))
                }
                contentItem: Label {
                    text: rdpConnectBtn.text
                    font.pixelSize: theme.fontPx(12)
                    font.bold: true
                    color: theme.accentForeground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }
}
