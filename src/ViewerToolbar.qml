import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: bar

    required property string protocol
    required property string hostName
    property string target: ""
    property string stateName: ""
    property int remoteWidth: 0
    property int remoteHeight: 0
    property bool hasSession: false
    property bool fitToWindow: false
    property bool viewOnly: false
    property bool dynamicResolution: false
    property bool fullscreen: false
    property bool audioEnabled: false
    property bool rightToLeft: false

    signal toggleFit()
    signal toggleViewOnly()
    signal toggleDynamicResolution()
    signal toggleFullscreen()
    signal sendClipboard()
    signal sendWindowsKey()
    signal sendCtrlAltDel()
    signal reconnect()
    signal closeSession()
    signal optionsClosed()

    readonly property bool isRdp: protocol === "rdp"
    readonly property bool connected: stateName === "connected"
    readonly property bool pending: stateName === "idle" || stateName === "connecting"
        || stateName === "auth_required" || stateName === "cert_required"
    readonly property bool canSendInput: connected && !viewOnly
    readonly property color muted: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.68)
    readonly property color outline: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.24)
    readonly property color hoverFill: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.09)
    readonly property color warning: theme.colors.yellow || "#e5a00d"
    readonly property color danger: theme.colors.red || "#e0265c"
    readonly property color statusColor: connected ? (theme.colors.green || "#5ec97a") : (pending ? warning : danger)
    readonly property string status: {
        void translator.language
        switch (stateName) {
        case "connected":
            return remoteWidth > 0
                ? qsTr("Connected · %1×%2").arg(remoteWidth).arg(remoteHeight)
                : qsTr("Connected")
        case "idle":
        case "connecting": return qsTr("Connecting…")
        case "auth_required": return qsTr("Authentication required")
        case "cert_required": return qsTr("Certificate check")
        case "disconnected": return qsTr("Disconnected")
        case "error": return qsTr("Connection error")
        default: return ""
        }
    }

    implicitHeight: Math.max(actionRow.implicitHeight, protocolBadge.implicitHeight) + 10
    color: theme.background

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)
    }

    RowLayout {
        anchors.left: parent.left
        anchors.leftMargin: 10
        anchors.right: actionRow.left
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
        clip: true

        ProtocolBadge {
            id: protocolBadge
            protocol: bar.protocol
            compact: bar.width < 520
        }

        Label {
            id: titleLabel
            objectName: bar.protocol + "ViewerTitle"
            text: bar.hostName
            font.pixelSize: theme.fontPx(12)
            font.bold: true
            elide: Text.ElideRight
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.maximumWidth: Math.min(implicitWidth, 240)
            HoverHandler { id: titleHover }
            ToolTip.visible: titleHover.hovered && titleLabel.truncated
            ToolTip.text: text
        }

        Label {
            visible: bar.width >= 760 && text !== "" && text !== bar.hostName
            text: bar.target
            font.family: theme.monoFont
            font.pixelSize: theme.fontPx(11)
            color: bar.muted
            elide: Text.ElideRight
            Layout.minimumWidth: 0
            Layout.maximumWidth: 190
        }

        Rectangle {
            visible: bar.hasSession
            implicitWidth: 7
            implicitHeight: 7
            radius: width / 2
            color: bar.statusColor
            Accessible.role: Accessible.StaticText
            Accessible.name: bar.status
            HoverHandler { id: statusHover }
            ToolTip.visible: statusHover.hovered && bar.status !== ""
            ToolTip.text: bar.status
        }

        Label {
            visible: bar.width >= 520 && text !== ""
            text: bar.status
            font.family: theme.monoFont
            font.pixelSize: theme.fontPx(11)
            color: bar.pending ? bar.warning : (bar.connected ? bar.muted : bar.danger)
            elide: Text.ElideRight
            Layout.minimumWidth: 0
            Layout.maximumWidth: 260
        }

        Label {
            visible: bar.width >= 850 && bar.audioEnabled
            text: qsTr("Audio")
            font.pixelSize: theme.fontPx(11)
            color: bar.muted
        }

        Item { Layout.fillWidth: true; Layout.preferredWidth: 0 }
    }

    Row {
        id: actionRow
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6

        ToolbarButton {
            id: optionsButton
            objectName: bar.protocol + "OptionsButton"
            glyph: "more"
            Accessible.description: bar.viewOnly ? qsTr("View only") : ""
            label: qsTr("Options")
            tint: bar.viewOnly ? bar.warning : theme.foreground
            selected: optionsMenu.opened || bar.viewOnly
            onClicked: optionsMenu.opened ? optionsMenu.close() : optionsMenu.open()

            Menu {
                id: optionsMenu
                objectName: bar.protocol + "OptionsMenu"
                popupType: Popup.Item
                x: bar.rightToLeft ? 0 : optionsButton.width - width
                y: optionsButton.height + 5
                width: Math.min(290, bar.width - 16)
                margins: 8
                padding: 4
                focus: true
                onClosed: bar.optionsClosed()
                background: Rectangle {
                    color: theme.background
                    border.color: bar.outline
                    border.width: 1
                    radius: Math.min(6, theme.radius)
                }

                OptionItem {
                    objectName: bar.protocol + "FitMenuItem"
                    glyph: "layers"
                    text: qsTr("Fit to window")
                    enabled: bar.hasSession
                    checkable: true
                    checked: bar.fitToWindow
                    onTriggered: bar.toggleFit()
                }
                OptionItem {
                    objectName: bar.protocol + "DynamicResMenuItem"
                    visible: bar.isRdp
                    enabled: visible && bar.hasSession
                    glyph: "refresh"
                    text: qsTr("Dynamic resolution")
                    checkable: true
                    checked: bar.dynamicResolution
                    onTriggered: bar.toggleDynamicResolution()
                }
                OptionItem {
                    objectName: bar.protocol + "ViewOnlyMenuItem"
                    glyph: "eye"
                    text: qsTr("View only")
                    enabled: bar.hasSession
                    checkable: true
                    checked: bar.viewOnly
                    onTriggered: bar.toggleViewOnly()
                }
                OptionItem {
                    objectName: bar.protocol + "ClipboardMenuItem"
                    glyph: "copy"
                    text: qsTr("Send clipboard")
                    enabled: bar.canSendInput
                    onTriggered: bar.sendClipboard()
                }
                OptionItem {
                    objectName: bar.protocol + "WinKeyMenuItem"
                    visible: bar.isRdp
                    enabled: visible && bar.canSendInput
                    glyph: "grid"
                    text: qsTr("Send Windows key")
                    onTriggered: bar.sendWindowsKey()
                }
                OptionItem {
                    objectName: bar.protocol + "CadMenuItem"
                    glyph: "lock"
                    text: qsTr("Send Ctrl+Alt+Del")
                    enabled: bar.canSendInput
                    onTriggered: bar.sendCtrlAltDel()
                }
                OptionItem {
                    objectName: bar.protocol + "ReconnectMenuItem"
                    glyph: "refresh"
                    text: qsTr("Reconnect")
                    enabled: bar.hasSession && !bar.pending
                    onTriggered: bar.reconnect()
                }
            }
        }

        ToolbarButton {
            objectName: bar.protocol + "FullscreenButton"
            glyph: bar.fullscreen ? "minimize" : "maximize"
            label: bar.fullscreen ? qsTr("Exit fullscreen (F11)") : qsTr("Fullscreen (F11)")
            selected: bar.fullscreen
            onClicked: bar.toggleFullscreen()
        }

        ToolbarButton {
            objectName: bar.protocol + "DisconnectButton"
            glyph: "x"
            label: qsTr("Disconnect (Ctrl+Shift+W)")
            tint: bar.danger
            onClicked: bar.closeSession()
        }
    }

    component ToolbarButton: Button {
        id: button
        required property string glyph
        required property string label
        property color tint: theme.foreground
        property bool selected: false

        implicitWidth: 32
        implicitHeight: 32
        padding: 0
        topInset: 0
        bottomInset: 0
        flat: true
        hoverEnabled: true
        focusPolicy: Qt.NoFocus
        Accessible.name: label
        ToolTip.visible: hovered
        ToolTip.text: label
        background: Rectangle {
            radius: Math.min(4, theme.radius)
            color: button.selected || button.down ? Qt.rgba(button.tint.r, button.tint.g, button.tint.b, 0.14)
                : (button.hovered ? bar.hoverFill : "transparent")
            border.width: 1
            border.color: button.selected ? button.tint : bar.outline
        }
        contentItem: Item {
            IconGlyph { anchors.centerIn: parent; name: button.glyph; size: 15; color: button.tint }
        }
    }

    component OptionItem: MenuItem {
        id: option
        required property string glyph

        implicitHeight: visible ? Math.max(34, implicitContentHeight + 10) : 0
        height: implicitHeight
        horizontalPadding: 9
        verticalPadding: 5
        Accessible.name: text
        background: Rectangle {
            radius: Math.min(4, theme.radius)
            color: option.highlighted || option.down ? bar.hoverFill : "transparent"
        }
        indicator: null
        contentItem: RowLayout {
            spacing: 9
            opacity: option.enabled ? 1 : 0.45
            LayoutMirroring.enabled: bar.rightToLeft
            LayoutMirroring.childrenInherit: true
            IconGlyph {
                name: option.glyph
                size: 14
                color: option.checked ? theme.accent : bar.muted
            }
            Label {
                text: option.text
                font.pixelSize: theme.fontPx(12)
                color: theme.foreground
                elide: Text.ElideRight
                Layout.fillWidth: true
                Layout.minimumWidth: 0
            }
            IconGlyph {
                visible: option.checkable
                opacity: option.checked ? 1 : 0
                name: "check"
                size: 13
                color: theme.accent
            }
        }
    }
}
