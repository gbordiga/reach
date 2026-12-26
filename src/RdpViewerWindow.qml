import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Reach 1.0

ApplicationWindow {
    id: rdpWin
    objectName: "rdpViewerWindow"

    property var session: null
    property bool showPassword: false
    property bool showDiagnostics: false
    property bool startedSession: false
    property int startupWaits: 0

    readonly property bool isFullscreen: visibility === Window.FullScreen
    readonly property bool connected: session !== null && session.state === "connected"
    readonly property bool connecting: session !== null && session.state === "connecting"
    readonly property bool needsAuth: session !== null && session.state === "auth_required"
    readonly property bool needsCertTrust: session !== null && session.state === "cert_required"
    readonly property bool isEnded: session !== null && (session.state === "error" || session.state === "disconnected")

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color dividerColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)
    readonly property color borderColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.22 : 0.26)
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.68 : 0.66)
    readonly property color subtleBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.05 : 0.06)
    readonly property color okColor: theme.colors.green || "#5ec97a"
    readonly property color warnColor: theme.colors.yellow || "#e5a00d"
    readonly property color dangerColor: theme.colors.red || "#e0265c"

    width: 1200
    height: 800
    minimumWidth: 640
    minimumHeight: 420
    visible: false
    color: theme.background
    title: {
        void translator.language
        const base = session ? (session.hostName || session.host) : qsTr("RDP")
        if (session && session.desktopName.length > 0 && session.desktopName !== base)
            return base + " — " + session.desktopName + " — Reach"
        return base + " — Reach"
    }

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    function toggleFullscreen() {
        if (isFullscreen)
            showNormal()
        else
            showFullScreen()
        canvas.forceActiveFocus()
    }

    function maybeStartInitialSession() {
        if (startedSession || !session)
            return
        if (session.state !== "idle") {
            startedSession = true
            return
        }
        const readyGeometry = viewport.width >= 200 && viewport.height >= 200
        if (!readyGeometry && startupWaits < 3) {
            startupWaits += 1
            startupTimer.restart()
            return
        }
        startedSession = true
        const w = readyGeometry ? Math.round(viewport.width) : 1280
        const h = readyGeometry ? Math.round(viewport.height) : 800
        session.start(w, h)
    }

    function scheduleRemoteResize() {
        if (!connected || !session || !session.dynamicResolution)
            return
        if (viewport.width < 200 || viewport.height < 200)
            return
        resizeTimer.restart()
    }

    function submitAuth() {
        if (!session)
            return
        const usr = userField.text.trim()
        const dom = domainField.text.trim()
        const pwd = passField.text
        const save = saveCheck.checked && session.canSaveCredentials && pwd !== ""
        passField.text = ""
        session.retryWithCredentials(usr, dom, pwd, save)
    }

    onClosing: function(close) {
        close.accepted = true
        if (session) {
            session.disconnectSession()
            session.notifyWindowClosed()
        }
        rdpWin.destroy()
    }

    onActiveChanged: {
        if (active && connected) {
            canvas.forceActiveFocus()
            if (!canvas.viewOnly && session)
                session.sendSystemClipboard()
        } else if (!active) {
            canvas.releaseAllHeldKeys()
        }
    }

    onSessionChanged: {
        startedSession = false
        startupWaits = 0
        if (session && visible && session.state === "idle")
            startupTimer.restart()
    }

    onVisibleChanged: {
        if (visible && session && !startedSession && session.state === "idle")
            startupTimer.restart()
    }

    Timer {
        id: startupTimer
        interval: 150
        repeat: false
        onTriggered: rdpWin.maybeStartInitialSession()
    }

    Timer {
        id: resizeTimer
        interval: 220
        repeat: false
        onTriggered: {
            if (rdpWin.session && rdpWin.connected && rdpWin.session.dynamicResolution
                    && viewport.width >= 200 && viewport.height >= 200) {
                rdpWin.session.requestRemoteResize(Math.round(viewport.width), Math.round(viewport.height))
            }
        }
    }

    Connections {
        target: rdpWin.session
        function onStateChanged() {
            if (!rdpWin.session)
                return
            if (rdpWin.session.state === "auth_required") {
                showPassword = false
                userField.text = rdpWin.session.username || ""
                domainField.text = rdpWin.session.domain || ""
                passField.text = ""
                saveCheck.checked = false
                if (rdpWin.session.needsUsername && userField.text.trim() === "")
                    userField.forceActiveFocus()
                else
                    passField.forceActiveFocus()
            } else if (rdpWin.session.state === "connected") {
                startedSession = true
                showDiagnostics = false
                canvas.forceActiveFocus()
                if (rdpWin.session.dynamicResolution
                        && viewport.width >= 200 && viewport.height >= 200
                        && (Math.abs(Math.round(viewport.width) - rdpWin.session.remoteWidth) > 2
                            || Math.abs(Math.round(viewport.height) - rdpWin.session.remoteHeight) > 2)) {
                    resizeTimer.restart()
                }
            } else if (rdpWin.session.state === "cert_required") {
                startedSession = true
                trustOnceBtn.forceActiveFocus()
            } else if (rdpWin.session.state === "error" || rdpWin.session.state === "disconnected") {
                startedSession = true
                showDiagnostics = (rdpWin.session.diagnosticLog && rdpWin.session.diagnosticLog.length > 0)
            }
        }
    }

    Shortcut {
        sequence: "F11"
        onActivated: rdpWin.toggleFullscreen()
    }

    Shortcut {
        sequence: "Ctrl+Shift+W"
        onActivated: rdpWin.close()
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: rdpWin.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Compact Omarchy-themed RDP session bar.
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 42
                color: theme.background

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 10

                    ProtocolBadge { protocol: "rdp" }

                    Label {
                        text: rdpWin.session ? (rdpWin.session.hostName || rdpWin.session.host) : qsTr("RDP")
                        font.pixelSize: 13
                        font.bold: true
                        elide: Text.ElideRight
                        Layout.maximumWidth: 220
                    }

                    Label {
                        text: rdpWin.session ? (rdpWin.session.host + ":" + rdpWin.session.port) : ""
                        font.family: theme.monoFont
                        font.pixelSize: theme.fontPx(11)
                        color: rdpWin.mutedColor
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        implicitWidth: 7
                        implicitHeight: 7
                        radius: 4
                        color: {
                            if (!rdpWin.session)
                                return rdpWin.mutedColor
                            if (rdpWin.connected)
                                return rdpWin.okColor
                            if (rdpWin.connecting || rdpWin.needsAuth || rdpWin.needsCertTrust)
                                return rdpWin.warnColor
                            return rdpWin.dangerColor
                        }
                    }

                    Label {
                        text: {
                            void translator.language
                            if (!rdpWin.session)
                                return ""
                            switch (rdpWin.session.state) {
                            case "connected":
                                return rdpWin.session.remoteWidth > 0
                                    ? qsTr("Connected · %1×%2").arg(rdpWin.session.remoteWidth).arg(rdpWin.session.remoteHeight)
                                    : qsTr("Connected")
                            case "connecting":
                                return qsTr("Connecting…")
                            case "auth_required":
                                return qsTr("Authentication required")
                            case "cert_required":
                                return qsTr("Certificate check")
                            case "disconnected":
                                return qsTr("Disconnected")
                            default:
                                return qsTr("Connection error")
                            }
                        }
                        font.family: theme.monoFont
                        font.pixelSize: theme.fontPx(11)
                        color: rdpWin.connected
                            ? theme.foreground
                            : ((rdpWin.connecting || rdpWin.needsAuth || rdpWin.needsCertTrust)
                               ? rdpWin.warnColor
                               : rdpWin.dangerColor)
                    }

                    Rectangle {
                        visible: rdpWin.session !== null && rdpWin.session.audioEnabled
                        implicitHeight: 20
                        implicitWidth: audioLbl.implicitWidth + 10
                        radius: Math.min(4, theme.radius)
                        color: rdpWin.subtleBg
                        border.width: 1
                        border.color: rdpWin.borderColor
                        Label {
                            id: audioLbl
                            anchors.centerIn: parent
                            text: qsTr("Audio")
                            font.pixelSize: 10
                            color: rdpWin.mutedColor
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Fit to window vs 1:1 native pixel scale.
                    Button {
                        id: fitBtn
                        objectName: "rdpFitButton"
                        implicitHeight: 28
                        topInset: 0
                        bottomInset: 0
                        verticalPadding: 0
                        leftPadding: 10
                        rightPadding: 10
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        Accessible.name: canvas.fitToWindow ? qsTr("Fit") : "1:1"
                        onClicked: {
                            canvas.fitToWindow = !canvas.fitToWindow
                            canvas.forceActiveFocus()
                        }
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: fitBtn.hovered ? rdpWin.subtleBg : "transparent"
                            border.width: 1
                            border.color: rdpWin.borderColor
                        }
                        contentItem: Label {
                            text: canvas.fitToWindow ? qsTr("Fit") : "1:1"
                            font.pixelSize: 11
                            font.bold: true
                            color: theme.foreground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }

                    // Dynamic Display Control resize toggle.
                    Button {
                        id: dynBtn
                        objectName: "rdpDynamicResButton"
                        implicitHeight: 28
                        topInset: 0
                        bottomInset: 0
                        verticalPadding: 0
                        leftPadding: 10
                        rightPadding: 10
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        Accessible.name: qsTr("Toggle automatic remote resize")
                        onClicked: {
                            if (!rdpWin.session)
                                return
                            rdpWin.session.dynamicResolution = !rdpWin.session.dynamicResolution
                            if (rdpWin.session.dynamicResolution && rdpWin.connected
                                    && viewport.width >= 200 && viewport.height >= 200) {
                                rdpWin.session.requestRemoteResize(Math.round(viewport.width), Math.round(viewport.height))
                            }
                            canvas.forceActiveFocus()
                        }
                        background: Rectangle {
                            readonly property bool dynOn: rdpWin.session !== null && rdpWin.session.dynamicResolution
                            radius: Math.min(4, theme.radius)
                            color: dynOn
                                ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                                : (dynBtn.hovered ? rdpWin.subtleBg : "transparent")
                            border.width: 1
                            border.color: dynOn
                                ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.45)
                                : rdpWin.borderColor
                        }
                        contentItem: Label {
                            readonly property bool dynOn: rdpWin.session !== null && rdpWin.session.dynamicResolution
                            text: qsTr("Auto size")
                            font.pixelSize: 11
                            font.bold: dynOn
                            color: dynOn ? theme.accent : theme.foreground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }

                    // View-only toggle.
                    Button {
                        id: viewOnlyBtn
                        objectName: "rdpViewOnlyButton"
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
                        onClicked: {
                            canvas.viewOnly = !canvas.viewOnly
                            canvas.forceActiveFocus()
                        }
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: canvas.viewOnly
                                ? Qt.rgba(rdpWin.warnColor.r, rdpWin.warnColor.g, rdpWin.warnColor.b, 0.18)
                                : (viewOnlyBtn.hovered ? rdpWin.subtleBg : "transparent")
                            border.width: 1
                            border.color: canvas.viewOnly
                                ? Qt.rgba(rdpWin.warnColor.r, rdpWin.warnColor.g, rdpWin.warnColor.b, 0.5)
                                : rdpWin.borderColor
                        }
                        contentItem: RowLayout {
                            spacing: 5
                            IconGlyph {
                                name: canvas.viewOnly ? "eye" : "edit"
                                size: 12
                                color: canvas.viewOnly ? rdpWin.warnColor : theme.foreground
                                Layout.alignment: Qt.AlignVCenter
                            }
                            Label {
                                text: qsTr("View only")
                                font.pixelSize: 11
                                font.bold: canvas.viewOnly
                                color: canvas.viewOnly ? rdpWin.warnColor : theme.foreground
                                verticalAlignment: Text.AlignVCenter
                                Layout.alignment: Qt.AlignVCenter
                            }
                        }
                    }

                    // Send Windows key without triggering local Hyprland Super keybind.
                    Button {
                        id: winKeyBtn
                        objectName: "rdpWinButton"
                        visible: rdpWin.connected && !canvas.viewOnly
                        implicitHeight: 28
                        topInset: 0
                        bottomInset: 0
                        verticalPadding: 0
                        leftPadding: 10
                        rightPadding: 10
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        Accessible.name: qsTr("Send Windows key")
                        onClicked: {
                            rdpWin.session.sendWinKey()
                            canvas.forceActiveFocus()
                        }
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: winKeyBtn.hovered ? rdpWin.subtleBg : "transparent"
                            border.width: 1
                            border.color: rdpWin.borderColor
                        }
                        contentItem: Label {
                            text: "Win"
                            font.family: theme.monoFont
                            font.pixelSize: theme.fontPx(11)
                            color: theme.foreground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }

                    // Send Ctrl+Alt+Del.
                    Button {
                        id: cadBtn
                        objectName: "rdpCadButton"
                        visible: rdpWin.connected && !canvas.viewOnly
                        implicitHeight: 28
                        topInset: 0
                        bottomInset: 0
                        verticalPadding: 0
                        leftPadding: 10
                        rightPadding: 10
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        Accessible.name: qsTr("Send Ctrl+Alt+Del")
                        onClicked: {
                            rdpWin.session.sendCtrlAltDel()
                            canvas.forceActiveFocus()
                        }
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: cadBtn.hovered ? rdpWin.subtleBg : "transparent"
                            border.width: 1
                            border.color: rdpWin.borderColor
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

                    // Send local clipboard text to remote Windows host.
                    Button {
                        id: clipBtn
                        objectName: "rdpClipboardButton"
                        visible: rdpWin.connected && !canvas.viewOnly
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
                            rdpWin.session.sendSystemClipboard()
                            canvas.forceActiveFocus()
                        }
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: clipBtn.hovered ? rdpWin.subtleBg : "transparent"
                            border.width: 1
                            border.color: rdpWin.borderColor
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

                    // Reconnect.
                    Button {
                        id: reconnectBtn
                        objectName: "rdpReconnectButton"
                        visible: rdpWin.isEnded
                        implicitHeight: 28
                        topInset: 0
                        bottomInset: 0
                        verticalPadding: 0
                        leftPadding: 10
                        rightPadding: 10
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: if (rdpWin.session) rdpWin.session.reconnect()
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: reconnectBtn.hovered ? rdpWin.subtleBg : "transparent"
                            border.width: 1
                            border.color: rdpWin.borderColor
                        }
                        contentItem: RowLayout {
                            spacing: 5
                            IconGlyph { name: "refresh"; size: 12; color: theme.foreground; Layout.alignment: Qt.AlignVCenter }
                            Label {
                                text: qsTr("Reconnect")
                                font.pixelSize: 11
                                color: theme.foreground
                                verticalAlignment: Text.AlignVCenter
                                Layout.alignment: Qt.AlignVCenter
                            }
                        }
                    }

                    // Fullscreen (F11). Super+F from Hyprland also works seamlessly without grab.
                    Button {
                        id: fsBtn
                        objectName: "rdpFullscreenButton"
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
                        onClicked: rdpWin.toggleFullscreen()
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: rdpWin.isFullscreen
                                ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                                : (fsBtn.hovered ? rdpWin.subtleBg : "transparent")
                            border.width: 1
                            border.color: rdpWin.isFullscreen
                                ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.45)
                                : rdpWin.borderColor
                        }
                        contentItem: Item {
                            IconGlyph {
                                anchors.centerIn: parent
                                name: "layers"
                                size: 13
                                color: rdpWin.isFullscreen ? theme.accent : theme.foreground
                            }
                        }
                    }

                    // Disconnect & close window.
                    Button {
                        id: closeBtn
                        objectName: "rdpDisconnectButton"
                        implicitHeight: 28
                        implicitWidth: 28
                        topInset: 0
                        bottomInset: 0
                        padding: 0
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        Accessible.name: qsTr("Disconnect (Ctrl+Shift+W)")
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Disconnect (Ctrl+Shift+W)")
                        onClicked: rdpWin.close()
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: closeBtn.hovered
                                ? Qt.rgba(rdpWin.dangerColor.r, rdpWin.dangerColor.g, rdpWin.dangerColor.b, 0.16)
                                : "transparent"
                            border.width: 1
                            border.color: rdpWin.borderColor
                        }
                        contentItem: Item {
                            IconGlyph { anchors.centerIn: parent; name: "x"; size: 13; color: rdpWin.dangerColor }
                        }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: rdpWin.dividerColor }

            // Remote desktop viewport.
            Item {
                id: viewport
                Layout.fillWidth: true
                Layout.fillHeight: true

                Rectangle {
                    anchors.fill: parent
                    color: "#0b0c0e"
                }

                onWidthChanged: {
                    if (!rdpWin.startedSession && rdpWin.visible)
                        startupTimer.restart()
                    else
                        rdpWin.scheduleRemoteResize()
                }
                onHeightChanged: {
                    if (!rdpWin.startedSession && rdpWin.visible)
                        startupTimer.restart()
                    else
                        rdpWin.scheduleRemoteResize()
                }

                Flickable {
                    id: flick
                    anchors.fill: parent
                    LayoutMirroring.enabled: false
                    clip: true
                    interactive: false
                    contentWidth: canvas.fitToWindow
                        ? viewport.width
                        : Math.max(viewport.width, canvas.contentSize.width)
                    contentHeight: canvas.fitToWindow
                        ? viewport.height
                        : Math.max(viewport.height, canvas.contentSize.height)
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {
                        visible: !canvas.fitToWindow && canvas.contentSize.height > viewport.height
                    }
                    ScrollBar.horizontal: ScrollBar {
                        visible: !canvas.fitToWindow && canvas.contentSize.width > viewport.width
                    }

                    RdpCanvasItem {
                        id: canvas
                        objectName: "rdpCanvas"
                        session: rdpWin.session
                        fitToWindow: true
                        viewOnly: false
                        width: flick.contentWidth
                        height: flick.contentHeight
                    }
                }

                // Connecting indicator overlay.
                Rectangle {
                    visible: rdpWin.connecting
                    anchors.centerIn: parent
                    width: Math.min(360, parent.width - 40)
                    implicitHeight: connCol.implicitHeight + 36
                    radius: Math.min(8, theme.radius)
                    color: Qt.rgba(theme.background.r, theme.background.g, theme.background.b, 0.94)
                    border.width: 1
                    border.color: rdpWin.borderColor

                    ColumnLayout {
                        id: connCol
                        anchors.centerIn: parent
                        width: parent.width - 40
                        spacing: 12

                        BusyIndicator {
                            Layout.alignment: Qt.AlignHCenter
                            running: rdpWin.connecting
                            Material.accent: theme.accent
                        }
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            font.pixelSize: 13
                            font.bold: true
                            text: rdpWin.session
                                ? qsTr("Connecting to %1…").arg(rdpWin.session.host + ":" + rdpWin.session.port)
                                : qsTr("Connecting…")
                        }
                    }
                }

                // In-window RDP authentication card.
                Rectangle {
                    objectName: "rdpAuthOverlay"
                    visible: rdpWin.needsAuth
                    anchors.centerIn: parent
                    width: Math.min(410, parent.width - 40)
                    implicitHeight: authCol.implicitHeight + 36
                    radius: Math.min(8, theme.radius)
                    color: theme.background
                    border.width: 1
                    border.color: rdpWin.borderColor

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
                                text: qsTr("RDP authentication required")
                                font.pixelSize: 14
                                font.bold: true
                                verticalAlignment: Text.AlignVCenter
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            text: rdpWin.session ? (rdpWin.session.host + ":" + rdpWin.session.port) : ""
                            font.family: theme.monoFont
                            font.pixelSize: theme.fontPx(12)
                            color: rdpWin.mutedColor
                        }

                        Rectangle {
                            visible: rdpWin.session !== null && rdpWin.session.errorMessage !== ""
                            Layout.fillWidth: true
                            implicitHeight: authErrLbl.implicitHeight + 16
                            radius: Math.min(4, theme.radius)
                            color: Qt.rgba(rdpWin.dangerColor.r, rdpWin.dangerColor.g, rdpWin.dangerColor.b, 0.14)
                            border.width: 1
                            border.color: Qt.rgba(rdpWin.dangerColor.r, rdpWin.dangerColor.g, rdpWin.dangerColor.b, 0.45)
                            Label {
                                id: authErrLbl
                                anchors.fill: parent
                                anchors.margins: 8
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                                color: rdpWin.dangerColor
                                text: rdpWin.session ? rdpWin.session.errorMessage : ""
                            }
                        }

                        TextField {
                            id: userField
                            objectName: "rdpAuthUserField"
                            Layout.fillWidth: true
                            placeholderText: qsTr("Username")
                            Material.roundedScale: theme.radius
                            Accessible.name: qsTr("Username")
                            Keys.onReturnPressed: passField.forceActiveFocus()
                            Keys.onEnterPressed: passField.forceActiveFocus()
                        }

                        TextField {
                            id: domainField
                            objectName: "rdpAuthDomainField"
                            Layout.fillWidth: true
                            placeholderText: qsTr("Domain (optional)")
                            Material.roundedScale: theme.radius
                            Accessible.name: qsTr("Domain (optional)")
                            Keys.onReturnPressed: passField.forceActiveFocus()
                            Keys.onEnterPressed: passField.forceActiveFocus()
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            TextField {
                                id: passField
                                objectName: "rdpAuthPassField"
                                Layout.fillWidth: true
                                placeholderText: qsTr("Password")
                                echoMode: rdpWin.showPassword ? TextInput.Normal : TextInput.Password
                                Material.roundedScale: theme.radius
                                Accessible.name: qsTr("Password")
                                Keys.onReturnPressed: rdpWin.submitAuth()
                                Keys.onEnterPressed: rdpWin.submitAuth()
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
                                Accessible.name: rdpWin.showPassword ? qsTr("Hide password") : qsTr("Show password")
                                ToolTip.visible: hovered
                                ToolTip.text: rdpWin.showPassword ? qsTr("Hide password") : qsTr("Show password")
                                onClicked: rdpWin.showPassword = !rdpWin.showPassword
                                contentItem: Item {
                                    IconGlyph {
                                        anchors.centerIn: parent
                                        name: rdpWin.showPassword ? "eye-off" : "eye"
                                        size: 15
                                        color: rdpWin.mutedColor
                                    }
                                }
                            }
                        }

                        CheckBox {
                            id: saveCheck
                            visible: rdpWin.session !== null && rdpWin.session.canSaveCredentials
                            text: qsTr("Save password in OS keyring")
                            padding: 0
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Item { Layout.fillWidth: true }
                            Button {
                                flat: true
                                implicitHeight: 36
                                topInset: 0
                                bottomInset: 0
                                verticalPadding: 0
                                leftPadding: 14
                                rightPadding: 14
                                Material.roundedScale: theme.radius
                                onClicked: rdpWin.close()
                                contentItem: Label {
                                    text: qsTr("Cancel")
                                    font.pixelSize: 13
                                    color: theme.foreground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                            Button {
                                id: rdpAuthSubmitBtn
                                objectName: "rdpAuthSubmitButton"
                                implicitHeight: 36
                                topInset: 0
                                bottomInset: 0
                                verticalPadding: 0
                                leftPadding: 18
                                rightPadding: 18
                                Material.roundedScale: theme.radius
                                onClicked: rdpWin.submitAuth()
                                background: Rectangle {
                                    color: theme.accent
                                    radius: Math.min(6, theme.radius)
                                    opacity: rdpAuthSubmitBtn.down ? 0.84 : (rdpAuthSubmitBtn.hovered ? 0.92 : 1.0)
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

                // Certificate verification / changed fingerprint overlay.
                Rectangle {
                    objectName: "rdpCertOverlay"
                    visible: rdpWin.needsCertTrust
                    anchors.centerIn: parent
                    width: Math.min(500, parent.width - 40)
                    implicitHeight: certCol.implicitHeight + 36
                    radius: Math.min(8, theme.radius)
                    color: theme.background
                    border.width: 1
                    border.color: rdpWin.borderColor

                    ColumnLayout {
                        id: certCol
                        anchors.fill: parent
                        anchors.margins: 18
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            IconGlyph { name: "alert"; size: 16; color: rdpWin.warnColor; Layout.alignment: Qt.AlignVCenter }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Server certificate changed")
                                font.pixelSize: 14
                                font.bold: true
                                verticalAlignment: Text.AlignVCenter
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            font.pixelSize: theme.fontPx(12)
                            color: rdpWin.mutedColor
                            text: rdpWin.session ? rdpWin.session.errorMessage : ""
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: certDetailsCol.implicitHeight + 16
                            radius: Math.min(4, theme.radius)
                            color: rdpWin.subtleBg
                            border.width: 1
                            border.color: rdpWin.borderColor

                            ColumnLayout {
                                id: certDetailsCol
                                anchors.fill: parent
                                anchors.margins: 8
                                spacing: 4
                                Label {
                                    Layout.fillWidth: true
                                    visible: text !== ""
                                    wrapMode: Text.WrapAnywhere
                                    font.family: theme.monoFont
                                    font.pixelSize: 10
                                    color: theme.foreground
                                    text: rdpWin.session && rdpWin.session.certSubject !== ""
                                        ? qsTr("Subject: %1").arg(rdpWin.session.certSubject) : ""
                                }
                                Label {
                                    Layout.fillWidth: true
                                    visible: text !== ""
                                    wrapMode: Text.WrapAnywhere
                                    font.family: theme.monoFont
                                    font.pixelSize: 10
                                    color: rdpWin.mutedColor
                                    text: rdpWin.session && rdpWin.session.certIssuer !== ""
                                        ? qsTr("Issuer: %1").arg(rdpWin.session.certIssuer) : ""
                                }
                                Label {
                                    Layout.fillWidth: true
                                    visible: text !== ""
                                    wrapMode: Text.WrapAnywhere
                                    font.family: theme.monoFont
                                    font.pixelSize: 10
                                    color: theme.foreground
                                    text: rdpWin.session && rdpWin.session.certFingerprint !== ""
                                        ? qsTr("Fingerprint: %1").arg(rdpWin.session.certFingerprint) : ""
                                }
                                Label {
                                    Layout.fillWidth: true
                                    visible: text !== ""
                                    wrapMode: Text.WrapAnywhere
                                    font.family: theme.monoFont
                                    font.pixelSize: 10
                                    color: rdpWin.mutedColor
                                    text: rdpWin.session && rdpWin.session.certOldFingerprint !== ""
                                        ? qsTr("Previous: %1").arg(rdpWin.session.certOldFingerprint) : ""
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Item { Layout.fillWidth: true }
                            Button {
                                flat: true
                                implicitHeight: 36
                                topInset: 0
                                bottomInset: 0
                                verticalPadding: 0
                                leftPadding: 14
                                rightPadding: 14
                                Material.roundedScale: theme.radius
                                onClicked: rdpWin.close()
                                contentItem: Label {
                                    text: qsTr("Cancel")
                                    font.pixelSize: 13
                                    color: theme.foreground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                            Button {
                                id: trustOnceBtn
                                flat: true
                                implicitHeight: 36
                                topInset: 0
                                bottomInset: 0
                                verticalPadding: 0
                                leftPadding: 14
                                rightPadding: 14
                                Material.roundedScale: theme.radius
                                onClicked: if (rdpWin.session) rdpWin.session.retryWithCertificateTrust(false)
                                background: Rectangle {
                                    radius: Math.min(4, theme.radius)
                                    color: trustOnceBtn.hovered ? rdpWin.subtleBg : "transparent"
                                    border.width: 1
                                    border.color: rdpWin.borderColor
                                }
                                contentItem: Label {
                                    text: qsTr("Trust once")
                                    font.pixelSize: 13
                                    color: theme.foreground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                            Button {
                                id: certTrustSaveBtn
                                implicitHeight: 36
                                topInset: 0
                                bottomInset: 0
                                verticalPadding: 0
                                leftPadding: 18
                                rightPadding: 18
                                Material.roundedScale: theme.radius
                                onClicked: if (rdpWin.session) rdpWin.session.retryWithCertificateTrust(true)
                                background: Rectangle {
                                    color: theme.accent
                                    radius: Math.min(6, theme.radius)
                                    opacity: certTrustSaveBtn.down ? 0.84 : (certTrustSaveBtn.hovered ? 0.92 : 1.0)
                                }
                                contentItem: Label {
                                    text: qsTr("Trust & save")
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
                    objectName: "rdpErrorOverlay"
                    visible: rdpWin.isEnded
                    anchors.centerIn: parent
                    width: Math.min(440, parent.width - 40)
                    implicitHeight: errCol.implicitHeight + 36
                    radius: Math.min(8, theme.radius)
                    color: theme.background
                    border.width: 1
                    border.color: rdpWin.borderColor

                    ColumnLayout {
                        id: errCol
                        anchors.fill: parent
                        anchors.margins: 18
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            IconGlyph { name: "alert"; size: 16; color: rdpWin.dangerColor; Layout.alignment: Qt.AlignVCenter }
                            Label {
                                Layout.fillWidth: true
                                text: rdpWin.session && rdpWin.session.state === "disconnected"
                                    ? qsTr("RDP session ended")
                                    : qsTr("Unable to connect via RDP")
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
                            color: rdpWin.mutedColor
                            selectionColor: theme.colors.selection || theme.accent
                            selectedTextColor: theme.foreground
                            text: (rdpWin.session && rdpWin.session.errorMessage !== "")
                                ? rdpWin.session.errorMessage
                                : qsTr("The connection to %1 was closed.").arg(rdpWin.session ? (rdpWin.session.host + ":" + rdpWin.session.port) : "")
                        }

                        Rectangle {
                            visible: rdpWin.session !== null && rdpWin.session.diagnosticLog !== ""
                            Layout.fillWidth: true
                            implicitHeight: Math.min(120, diagScroll.implicitHeight + 12)
                            radius: Math.min(4, theme.radius)
                            color: rdpWin.subtleBg
                            border.width: 1
                            border.color: rdpWin.borderColor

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
                                    color: rdpWin.mutedColor
                                    text: rdpWin.session ? rdpWin.session.diagnosticLog : ""
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Item { Layout.fillWidth: true }
                            Button {
                                flat: true
                                implicitHeight: 36
                                topInset: 0
                                bottomInset: 0
                                verticalPadding: 0
                                leftPadding: 14
                                rightPadding: 14
                                Material.roundedScale: theme.radius
                                onClicked: rdpWin.close()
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
                                onClicked: if (rdpWin.session) rdpWin.session.reconnect()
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
