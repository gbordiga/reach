import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "qrc:/TabCycle.js" as TabCycle
import Uplink 1.0

ApplicationWindow {
    id: vncWin
    objectName: "vncViewerWindow"
    visible: true
    width: 1120
    height: 720
    minimumWidth: 360
    minimumHeight: 480
    title: (session ? session.title : qsTr("VNC")) + " — Uplink"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    ToolTipStyle {}

    property var session: null
    property bool showPassword: false
    property bool isFullscreen: visibility === Window.FullScreen
    property bool startedSession: false

    Component.onCompleted: {
        if (session && !startedSession) {
            startedSession = true
            session.start()
        }
    }
    onSessionChanged: {
        if (session && !startedSession) {
            startedSession = true
            session.start()
        }
    }

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color borderColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, Qt.platform.os === "windows" ? 0.10 : (theme.light ? 0.22 : 0.26))
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.68 : 0.66)
    readonly property color subtleBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.05 : 0.06)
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
        sequence: "Tab"
        context: Qt.WindowShortcut
        enabled: session !== null && (session.state === "auth_required" || session.state === "error" || session.state === "disconnected")
        onActivated: {
            const overlay = session.state === "auth_required" ? vncAuthOverlay : vncErrorOverlay
            TabCycle.cycleRoots([overlay], vncWin.activeFocusItem, true)
        }
    }
    Shortcut {
        sequences: ["Shift+Tab", "Backtab"]
        context: Qt.WindowShortcut
        enabled: session !== null && (session.state === "auth_required" || session.state === "error" || session.state === "disconnected")
        onActivated: {
            const overlay = session.state === "auth_required" ? vncAuthOverlay : vncErrorOverlay
            TabCycle.cycleRoots([overlay], vncWin.activeFocusItem, false)
        }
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

            ViewerToolbar {
                visible: !vncWin.isFullscreen
                Layout.fillWidth: true
                protocol: "vnc"
                hostName: vncWin.session ? vncWin.session.title : qsTr("VNC")
                target: vncWin.session ? vncWin.session.targetDisplay : ""
                stateName: vncWin.session ? vncWin.session.state : ""
                remoteWidth: vncWin.session ? vncWin.session.remoteWidth : 0
                remoteHeight: vncWin.session ? vncWin.session.remoteHeight : 0
                hasSession: vncWin.session !== null
                fitToWindow: vncWin.session !== null && vncWin.session.fitToWindow
                viewOnly: vncWin.session !== null && vncWin.session.viewOnly
                fullscreen: vncWin.isFullscreen
                rightToLeft: vncWin.rightToLeft

                onToggleFit: vncWin.session.fitToWindow = !vncWin.session.fitToWindow
                onToggleViewOnly: vncWin.session.viewOnly = !vncWin.session.viewOnly
                onToggleFullscreen: vncWin.toggleFullscreen()
                onSendClipboard: vncWin.session.sendSystemClipboard()
                onSendCtrlAltDel: vncWin.session.sendCtrlAltDel()
                onReconnect: vncWin.session.reconnect()
                onCloseSession: vncWin.close()
                onOptionsClosed: {
                    if (vncWin.session && vncWin.session.state === "connected")
                        vncWin.activeCanvas().forceActiveFocus()
                }
            }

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
                            font.pixelSize: theme.fontPx(12)
                            font.bold: true
                            text: session ? qsTr("Connecting to %1…").arg(session.targetDisplay) : ""
                        }
                    }
                }

                // In-window VNC authentication card.
                Rectangle {
                    id: vncAuthOverlay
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
                                font.pixelSize: theme.fontPx(15)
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
                                font.pixelSize: theme.fontPx(12)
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
                                    font.pixelSize: theme.fontPx(12)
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

                // Error / disconnected banner overlay.
                Rectangle {
                    id: vncErrorOverlay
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
                                font.pixelSize: theme.fontPx(15)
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
                                    font.pixelSize: theme.fontPx(10)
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
                                    font.pixelSize: theme.fontPx(12)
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
            }
        }
    }
}
