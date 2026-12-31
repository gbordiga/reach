import QtQuick
import QtQuick.Window

// Minimal headless host used when Uplink is invoked with `--connect <id>` (e.g., from the Omarchy bar plugin).
// Never loads Main.qml: opens only the RDP/VNC viewer window, or quits cleanly after launching SSH/Web.
QtObject {
    id: host

    property var openWindows: []

    readonly property var conn: Connections {
        target: backend

        function onRdpSessionRequested(session) {
            const comp = Qt.createComponent("qrc:/RdpViewerWindow.qml")
            if (comp.status !== Component.Ready) {
                console.warn("RdpViewerWindow load error:", comp.errorString())
                if (session)
                    session.notifyWindowClosed()
                Qt.exit(1)
                return
            }
            const viewer = comp.createObject(null, { session: session }) as Window
            if (!viewer) {
                console.warn("RdpViewerWindow createObject returned null")
                if (session)
                    session.notifyWindowClosed()
                Qt.exit(1)
                return
            }
            host.openWindows = host.openWindows.concat([viewer])
            viewer.closing.connect(function() {
                quitTimer.restart()
            })
            if (session && session.startFullscreen)
                viewer.showFullScreen()
            else
                viewer.show()
            viewer.raise()
            viewer.requestActivate()
        }

        function onVncSessionRequested(session) {
            const comp = Qt.createComponent("qrc:/VncViewerWindow.qml")
            if (comp.status !== Component.Ready) {
                console.warn("VncViewerWindow load error:", comp.errorString())
                if (session)
                    session.notifyWindowClosed()
                Qt.exit(1)
                return
            }
            const viewer = comp.createObject(null, { session: session }) as Window
            if (!viewer) {
                console.warn("VncViewerWindow createObject returned null")
                if (session)
                    session.notifyWindowClosed()
                Qt.exit(1)
                return
            }
            host.openWindows = host.openWindows.concat([viewer])
            viewer.closing.connect(function() {
                quitTimer.restart()
            })
            viewer.show()
            viewer.raise()
            viewer.requestActivate()
        }

        function onLaunchSucceeded(id, protocol) {
            if (protocol !== "rdp" && protocol !== "vnc")
                quitTimer.restart()
        }

        function onLaunchUnreachable(id, name, protocol, targetDisplay, reason) {
            console.warn(name + " (" + targetDisplay + ") is unreachable: " + reason)
            Qt.exit(1)
        }

        function onLaunchFailed(id, name, protocol, reason) {
            console.warn("Launch failed for " + name + ": " + reason)
            Qt.exit(1)
        }

        function onRdpErrorDialog(id, name, reason, certError) {
            console.warn("RDP error for " + name + ": " + reason)
            Qt.exit(1)
        }
    }

    readonly property Timer quitTimer: Timer {
        id: quitTimer
        interval: 200
        repeat: false
        onTriggered: Qt.quit()
    }
}
