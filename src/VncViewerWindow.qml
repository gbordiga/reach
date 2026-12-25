import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Reach 1.0

ApplicationWindow {
    id: vncWin
    objectName: "vncViewerWindow"
    visible: true
    width: 1120
    height: 720
    minimumWidth: 640
    minimumHeight: 480
    title: (session ? session.title : qsTr("VNC")) + " — Reach"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    property var session: null
    property bool showPassword: false
    property bool isFullscreen: visibility === Window.FullScreen

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color dividerColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)
    readonly property color borderColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.22 : 0.26)
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.68 : 0.66)
    readonly property color subtleBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.05 : 0.06)
    readonly property color okColor: theme.colors.green || "#5ec97a"
    readonly property color warnColor: theme.colors.yellow || "#e5a00d"
    readonly property color dangerColor: theme.colors.red || "#e0265c"

    function toggleFullscreen() {
        if (vncWin.visibility === Window.FullScreen)
            vncWin.showNormal()
        else
            vncWin.showFullScreen()
    }

    function activeCanvas() {
        return (session && session.fitToWindow) ? fitCanvas : fullCanvas
    }

    function submitAuth() {
        if (!session)
            return
        const pwd = vncPassField.text
        const usr = vncUserField.text.trim()
        const save = vncSaveCheck.checked && session.canSaveKeyring && pwd !== ""
        vncPassField.text = ""
        session.retryWithCredentials(usr, pwd, save)
    }

    Connections {
        target: session
        function onStateChanged() {
            if (!session)
                return
            if (session.state === "auth_required") {
                showPassword = false
                vncUserField.text = session.username || ""
                vncPassField.text = ""
                vncSaveCheck.checked = false
                if (session.needsUsername && vncUserField.text.trim() === "")
                    vncUserField.forceActiveFocus()
                else
                    vncPassField.forceActiveFocus()
            } else if (session.state === "connected") {
                activeCanvas().forceActiveFocus()
            }
        }
    }

    onClosing: function(close) {
        close.accepted = true
        if (session) {
            session.disconnectSession()
            session.notifyWindowClosed()
        }
        vncWin.destroy()
    }

    Shortcut {
        sequence: "F11"
        onActivated: vncWin.toggleFullscreen()
    }

    Shortcut {
        sequence: "Ctrl+Shift+W"
        onActivated: vncWin.close()
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: vncWin.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Compact Omarchy-themed VNC session bar.
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 42
                color: theme.background

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 10

                    ProtocolBadge { protocol: "vnc" }

                    Label {
                        text: session ? session.title : qsTr("VNC")
                        font.pixelSize: 13
                        font.bold: true
                        elide: Text.ElideRight
                        Layout.maximumWidth: 220
                    }

                    Label {
                        text: session ? session.targetDisplay : ""
                        font.family: theme.monoFont
                        font.pixelSize: theme.fontPx(11)
                        color: vncWin.mutedColor
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        implicitWidth: 7
                        implicitHeight: 7
                        radius: 4
                        color: {
                            if (!session)
                                return vncWin.mutedColor
                            if (session.state === "connected")
                                return vncWin.okColor
                            if (session.state === "connecting" || session.state === "auth_required")
                                return vncWin.warnColor
                            return vncWin.dangerColor
                        }
                    }

                    Label {
                        text: {
                            if (!session)
                                return ""
                            switch (session.state) {
                            case "connected":
                                return session.remoteWidth > 0
                                    ? qsTr("Connected · %1×%2").arg(session.remoteWidth).arg(session.remoteHeight)
                                    : qsTr("Connected")
                            case "connecting":
                                return qsTr("Connecting…")
                            case "auth_required":
                                return qsTr("Authentication required")
                            case "disconnected":
                                return qsTr("Disconnected")
                            default:
                                return qsTr("Connection error")
                            }
                        }
                        font.family: theme.monoFont
                        font.pixelSize: theme.fontPx(11)
                        color: vncWin.mutedColor
                    }

                    Item { Layout.fillWidth: true }

                    // Scaling toggle: Fit to window vs 1:1 native pixels.
                    Button {
                        id: fitBtn
                        objectName: "vncFitButton"
                        visible: session !== null
                        implicitHeight: 28
                        topInset: 0
                        bottomInset: 0
                        verticalPadding: 0
                        leftPadding: 10
                        rightPadding: 10
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        Accessible.name: (session && session.fitToWindow) ? qsTr("Fit") : "1:1"
                        onClicked: {
                            session.fitToWindow = !session.fitToWindow
                            vncWin.activeCanvas().forceActiveFocus()
                        }
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: (session && session.fitToWindow)
                                ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                                : (fitBtn.hovered ? vncWin.subtleBg : "transparent")
                            border.width: 1
                            border.color: (session && session.fitToWindow)
                                ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.45)
                                : vncWin.borderColor
                        }
                        contentItem: Label {
                            text: (session && session.fitToWindow) ? qsTr("Fit") : "1:1"
                            font.family: theme.monoFont
                            font.pixelSize: theme.fontPx(11)
                            font.bold: true
                            color: (session && session.fitToWindow) ? theme.accent : theme.foreground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }

                    // View-only safety toggle.
                    Button {
                        id: viewOnlyBtn
                        objectName: "vncViewOnlyButton"
                        visible: session !== null
                        implicitHeight: 28
                        topInset: 0
                        bottomInset: 0
                        verticalPadding: 0
                        leftPadding: 10
                        rightPadding: 10
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        Accessible.name: qsTr("Toggle view-only mode")
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Toggle view-only mode")
                        onClicked: {
                            session.viewOnly = !session.viewOnly
                            vncWin.activeCanvas().forceActiveFocus()
                        }
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: (session && session.viewOnly)
                                ? Qt.rgba(vncWin.warnColor.r, vncWin.warnColor.g, vncWin.warnColor.b, 0.18)
                                : (viewOnlyBtn.hovered ? vncWin.subtleBg : "transparent")
                            border.width: 1
                            border.color: (session && session.viewOnly)
                                ? Qt.rgba(vncWin.warnColor.r, vncWin.warnColor.g, vncWin.warnColor.b, 0.5)
                                : vncWin.borderColor
                        }
                        contentItem: RowLayout {
                            spacing: 5
                            IconGlyph {
                                name: (session && session.viewOnly) ? "eye" : "edit"
                                size: 12
                                color: (session && session.viewOnly) ? vncWin.warnColor : theme.foreground
                                Layout.alignment: Qt.AlignVCenter
                            }
                            Label {
                                text: qsTr("View only")
                                font.pixelSize: 11
                                font.bold: session && session.viewOnly
                                color: (session && session.viewOnly) ? vncWin.warnColor : theme.foreground
                                verticalAlignment: Text.AlignVCenter
                                Layout.alignment: Qt.AlignVCenter
                            }
                        }
                    }

                    // Send Ctrl+Alt+Del.
                    Button {
                        id: cadBtn
                        visible: session !== null && session.state === "connected" && !session.viewOnly
                        implicitHeight: 28
                        topInset: 0
                        bottomInset: 0
                        verticalPadding: 0
                        leftPadding: 10
                        rightPadding: 10
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: {
                            session.sendCtrlAltDel()
                            vncWin.activeCanvas().forceActiveFocus()
                        }
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: cadBtn.hovered ? vncWin.subtleBg : "transparent"
                            border.width: 1
                            border.color: vncWin.borderColor
                        }
                        contentItem: Label {
                            text: "Ctrl+Alt+Del"
                            font.family: theme.monoFont
                            font.pixelSize: theme.fontPx(11)
                            color: theme.foreground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }

                    // Send local clipboard text to remote VNC desktop.
                    Button {
                        id: clipBtn
                        visible: session !== null && session.state === "connected" && !session.viewOnly
                        implicitHeight: 28
                        topInset: 0
                        bottomInset: 0
                        verticalPadding: 0
                        leftPadding: 10
                        rightPadding: 10
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        Accessible.name: qsTr("Send clipboard text to remote host")
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Send clipboard text to remote host")
                        onClicked: {
                            session.sendSystemClipboard()
                            vncWin.activeCanvas().forceActiveFocus()
                        }
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: clipBtn.hovered ? vncWin.subtleBg : "transparent"
                            border.width: 1
                            border.color: vncWin.borderColor
                        }
                        contentItem: RowLayout {
                            spacing: 5
                            IconGlyph { name: "copy"; size: 12; color: theme.foreground; Layout.alignment: Qt.AlignVCenter }
                            Label {
                                text: qsTr("Send clipboard")
                                font.pixelSize: 11
                                color: theme.foreground
                                verticalAlignment: Text.AlignVCenter
                                Layout.alignment: Qt.AlignVCenter
                            }
                        }
                    }

                    // Reconnect when disconnected or errored.
                    Button {
                        id: reconnectBtn
                        visible: session !== null && (session.state === "error" || session.state === "disconnected")
                        implicitHeight: 28
                        topInset: 0
                        bottomInset: 0
                        verticalPadding: 0
                        leftPadding: 10
                        rightPadding: 10
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: session.reconnect()
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: theme.accent
                            opacity: reconnectBtn.down ? 0.84 : (reconnectBtn.hovered ? 0.92 : 1.0)
                        }
                        contentItem: RowLayout {
                            spacing: 5
                            IconGlyph { name: "refresh"; size: 12; color: theme.accentForeground; Layout.alignment: Qt.AlignVCenter }
                            Label {
                                text: qsTr("Reconnect")
                                font.pixelSize: 11
                                font.bold: true
                                color: theme.accentForeground
                                verticalAlignment: Text.AlignVCenter
                                Layout.alignment: Qt.AlignVCenter
                            }
                        }
                    }

                    Button {
                        id: fsBtn
                        implicitWidth: 28
                        implicitHeight: 28
                        topInset: 0
                        bottomInset: 0
                        padding: 0
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        Accessible.name: qsTr("Fullscreen (F11)")
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Fullscreen (F11)")
                        onClicked: vncWin.toggleFullscreen()
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: fsBtn.hovered ? vncWin.subtleBg : "transparent"
                            border.width: 1
                            border.color: vncWin.borderColor
                        }
                        contentItem: Item {
                            IconGlyph { anchors.centerIn: parent; name: "layers"; size: 13; color: theme.foreground }
                        }
                    }

                    Button {
                        id: closeBtn
                        implicitWidth: 28
                        implicitHeight: 28
                        topInset: 0
                        bottomInset: 0
                        padding: 0
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        Accessible.name: qsTr("Disconnect (Ctrl+Shift+W)")
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Disconnect (Ctrl+Shift+W)")
                        onClicked: vncWin.close()
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: closeBtn.hovered ? Qt.rgba(vncWin.dangerColor.r, vncWin.dangerColor.g, vncWin.dangerColor.b, 0.16) : "transparent"
                            border.width: 1
                            border.color: vncWin.borderColor
                        }
                        contentItem: Item {
                            IconGlyph { anchors.centerIn: parent; name: "x"; size: 13; color: vncWin.dangerColor }
                        }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: vncWin.dividerColor }

            // Remote framebuffer viewport.
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                Rectangle {
                    anchors.fill: parent
                    color: "#0b0c0e"
                }

                VncCanvasItem {
                    id: fitCanvas
                    objectName: "vncFitCanvas"
                    anchors.fill: parent
                    visible: session !== null && session.fitToWindow
                    enabled: visible
                    session: vncWin.session
                }

                Flickable {
                    id: oneToOneFlick
                    anchors.fill: parent
                    clip: true
                    visible: session !== null && !session.fitToWindow
                    contentWidth: Math.max(width, fullCanvas.contentSize.width)
                    contentHeight: Math.max(height, fullCanvas.contentSize.height)
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    ScrollBar.horizontal: ScrollBar {}

                    VncCanvasItem {
                        id: fullCanvas
                        objectName: "vncFullCanvas"
                        width: oneToOneFlick.contentWidth
                        height: oneToOneFlick.contentHeight
                        enabled: oneToOneFlick.visible
                        session: vncWin.session
                    }
                }

                // Connecting indicator overlay.
                Rectangle {
                    visible: session !== null && session.state === "connecting"
                    anchors.centerIn: parent
                    width: Math.min(360, parent.width - 40)
                    implicitHeight: connCol.implicitHeight + 36
                    radius: Math.min(8, theme.radius)
                    color: Qt.rgba(theme.background.r, theme.background.g, theme.background.b, 0.94)
                    border.width: 1
                    border.color: vncWin.borderColor

                    ColumnLayout {
                        id: connCol
                        anchors.centerIn: parent
                        width: parent.width - 40
                        spacing: 12

                        BusyIndicator {
                            Layout.alignment: Qt.AlignHCenter
                            running: session !== null && session.state === "connecting"
                            Material.accent: theme.accent
                        }
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            font.pixelSize: 13
                            font.bold: true
                            text: session ? qsTr("Connecting to %1…").arg(session.targetDisplay) : ""
                        }
                    }
                }

                // In-window VNC authentication card.
                Rectangle {
                    objectName: "vncAuthOverlay"
                    visible: session !== null && session.state === "auth_required"
                    anchors.centerIn: parent
                    width: Math.min(400, parent.width - 40)
                    implicitHeight: authCol.implicitHeight + 36
                    radius: Math.min(8, theme.radius)
                    color: theme.background
                    border.width: 1
                    border.color: vncWin.borderColor

                    ColumnLayout {
                        id: authCol
                        anchors.fill: parent
                        anchors.margins: 18
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            IconGlyph { name: "lock"; size: 15; color: theme.accent; Layout.alignment: Qt.AlignVCenter }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("VNC authentication required")
                                font.pixelSize: 14
                                font.bold: true
                                verticalAlignment: Text.AlignVCenter
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            text: session ? session.targetDisplay : ""
                            font.family: theme.monoFont
                            font.pixelSize: theme.fontPx(12)
                            color: vncWin.mutedColor
                        }

                        Rectangle {
                            visible: session !== null && session.errorMessage !== ""
                            Layout.fillWidth: true
                            implicitHeight: authErrLbl.implicitHeight + 16
                            radius: Math.min(4, theme.radius)
                            color: Qt.rgba(vncWin.dangerColor.r, vncWin.dangerColor.g, vncWin.dangerColor.b, 0.14)
                            border.width: 1
                            border.color: Qt.rgba(vncWin.dangerColor.r, vncWin.dangerColor.g, vncWin.dangerColor.b, 0.45)
                            Label {
                                id: authErrLbl
                                anchors.fill: parent
                                anchors.margins: 8
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                                color: vncWin.dangerColor
                                text: session ? session.errorMessage : ""
                            }
                        }

                        TextField {
                            id: vncUserField
                            visible: session !== null && session.needsUsername
                            Layout.fillWidth: true
                            placeholderText: qsTr("Username")
                            Material.roundedScale: theme.radius
                            Keys.onReturnPressed: vncPassField.forceActiveFocus()
                            Keys.onEnterPressed: vncPassField.forceActiveFocus()
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            TextField {
                                id: vncPassField
                                objectName: "vncAuthPasswordField"
                                Layout.fillWidth: true
                                placeholderText: qsTr("VNC password")
                                echoMode: vncWin.showPassword ? TextInput.Normal : TextInput.Password
                                Material.roundedScale: theme.radius
                                Keys.onReturnPressed: vncWin.submitAuth()
                                Keys.onEnterPressed: vncWin.submitAuth()
                            }
                            Button {
                                implicitWidth: 38
                                implicitHeight: 38
                                topInset: 0
                                bottomInset: 0
                                padding: 0
                                flat: true
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                Accessible.name: vncWin.showPassword ? qsTr("Hide password") : qsTr("Show password")
                                ToolTip.visible: hovered
                                ToolTip.text: vncWin.showPassword ? qsTr("Hide password") : qsTr("Show password")
                                onClicked: vncWin.showPassword = !vncWin.showPassword
                                contentItem: Item {
                                    IconGlyph {
                                        anchors.centerIn: parent
                                        name: vncWin.showPassword ? "eye-off" : "eye"
                                        size: 15
                                        color: vncWin.mutedColor
                                    }
                                }
                            }
                        }

                        CheckBox {
                            id: vncSaveCheck
                            visible: session !== null && session.canSaveKeyring
                            text: qsTr("Save password in OS keyring")
                            padding: 0
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Item { Layout.fillWidth: true }
                            Button {
                                text: qsTr("Cancel")
                                flat: true
                                implicitHeight: 36
                                topInset: 0
                                bottomInset: 0
                                verticalPadding: 0
                                leftPadding: 14
                                rightPadding: 14
                                Material.roundedScale: theme.radius
                                onClicked: vncWin.close()
                                contentItem: Label {
                                    text: qsTr("Cancel")
                                    font.pixelSize: 13
                                    color: theme.foreground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                            Button {
                                id: vncAuthSubmitBtn
                                objectName: "vncAuthSubmitButton"
                                implicitHeight: 36
                                topInset: 0
                                bottomInset: 0
                                verticalPadding: 0
                                leftPadding: 18
                                rightPadding: 18
                                Material.roundedScale: theme.radius
                                onClicked: vncWin.submitAuth()
                                background: Rectangle {
                                    color: theme.accent
                                    radius: Math.min(6, theme.radius)
                                    opacity: vncAuthSubmitBtn.down ? 0.84 : (vncAuthSubmitBtn.hovered ? 0.92 : 1.0)
                                }
                                contentItem: Label {
                                    text: qsTr("Connect")
                                    font.pixelSize: 13
                                    font.bold: true
                                    color: theme.accentForeground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                        }
                    }
                }

                // Error / disconnected banner overlay.
                Rectangle {
                    objectName: "vncErrorOverlay"
                    visible: session !== null && (session.state === "error" || session.state === "disconnected")
                    anchors.centerIn: parent
                    width: Math.min(420, parent.width - 40)
                    implicitHeight: errCol.implicitHeight + 36
                    radius: Math.min(8, theme.radius)
                    color: theme.background
                    border.width: 1
                    border.color: vncWin.borderColor

                    ColumnLayout {
                        id: errCol
                        anchors.fill: parent
                        anchors.margins: 18
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            IconGlyph { name: "alert"; size: 16; color: vncWin.dangerColor; Layout.alignment: Qt.AlignVCenter }
                            Label {
                                Layout.fillWidth: true
                                text: session && session.state === "disconnected"
                                    ? qsTr("VNC session ended")
                                    : qsTr("Unable to connect via VNC")
                                font.pixelSize: 14
                                font.bold: true
                                verticalAlignment: Text.AlignVCenter
                            }
                        }

                        TextEdit {
                            Layout.fillWidth: true
                            readOnly: true
                            selectByMouse: true
                            activeFocusOnTab: false
                            wrapMode: TextEdit.Wrap
                            font.pixelSize: theme.fontPx(12)
                            color: vncWin.mutedColor
                            selectionColor: theme.colors.selection || theme.accent
                            selectedTextColor: theme.foreground
                            text: (session && session.errorMessage !== "")
                                ? session.errorMessage
                                : qsTr("The connection to %1 was closed.").arg(session ? session.targetDisplay : "")
                        }

                        Rectangle {
                            visible: session !== null && session.diagnosticLog !== ""
                            Layout.fillWidth: true
                            implicitHeight: Math.min(110, diagScroll.implicitHeight + 12)
                            radius: Math.min(4, theme.radius)
                            color: vncWin.subtleBg
                            border.width: 1
                            border.color: vncWin.borderColor

                            ScrollView {
                                id: diagScroll
                                anchors.fill: parent
                                anchors.margins: 6
                                clip: true
                                TextArea {
                                    readOnly: true
                                    selectByMouse: true
                                    wrapMode: TextEdit.Wrap
                                    padding: 0
                                    background: null
                                    font.pixelSize: 10
                                    font.family: "monospace"
                                    color: vncWin.mutedColor
                                    text: session ? session.diagnosticLog : ""
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Item { Layout.fillWidth: true }
                            Button {
                                text: qsTr("Close")
                                flat: true
                                implicitHeight: 36
                                topInset: 0
                                bottomInset: 0
                                verticalPadding: 0
                                leftPadding: 14
                                rightPadding: 14
                                Material.roundedScale: theme.radius
                                onClicked: vncWin.close()
                                contentItem: Label {
                                    text: qsTr("Close")
                                    font.pixelSize: 13
                                    color: theme.foreground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                            Button {
                                id: retryOverlayBtn
                                implicitHeight: 36
                                topInset: 0
                                bottomInset: 0
                                verticalPadding: 0
                                leftPadding: 18
                                rightPadding: 18
                                Material.roundedScale: theme.radius
                                onClicked: if (session) session.reconnect()
                                background: Rectangle {
                                    color: theme.accent
                                    radius: Math.min(6, theme.radius)
                                    opacity: retryOverlayBtn.down ? 0.84 : (retryOverlayBtn.hovered ? 0.92 : 1.0)
                                }
                                contentItem: Label {
                                    text: qsTr("Reconnect")
                                    font.pixelSize: 13
                                    font.bold: true
                                    color: theme.accentForeground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
