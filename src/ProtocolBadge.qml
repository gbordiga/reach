import QtQuick
import QtQuick.Controls

Rectangle {
    id: badge
    property string protocol: "ssh"
    property bool compact: false

    readonly property string label: {
        switch (protocol) {
        case "ssh": return "SSH"
        case "rdp": return "RDP"
        case "vnc": return "VNC"
        case "web": return "WEB"
        case "ssh-key": return "KEY"
        case "password": return "PWD"
        case "user": return "USER"
        default: return protocol.toUpperCase()
        }
    }

    readonly property color tint: {
        switch (protocol) {
        case "ssh": return theme.colors.green || theme.accent
        case "rdp": return theme.colors.blue || theme.accent
        case "vnc": return theme.colors.orange || theme.accent
        case "web": return theme.colors.cyan || theme.accent
        case "ssh-key": return theme.colors.green || theme.accent
        case "password": return theme.colors.blue || theme.accent
        case "user": return theme.colors.cyan || theme.accent
        default: return theme.accent
        }
    }

    implicitWidth: Math.max(theme.spacePx(compact ? 44 : 52), lbl.implicitWidth + theme.spacePx(compact ? 12 : 16))
    implicitHeight: Math.max(theme.spacePx(compact ? 20 : 22), lbl.implicitHeight + 6)
    radius: Math.min(4, theme.radius)
    color: Qt.rgba(tint.r, tint.g, tint.b, Qt.platform.os === "windows" ? (theme.light ? 0.10 : 0.16) : (theme.light ? 0.14 : 0.22))
    border.width: 1
    border.color: Qt.rgba(tint.r, tint.g, tint.b, Qt.platform.os === "windows" ? (theme.light ? 0.22 : 0.30) : (theme.light ? 0.35 : 0.45))

    Label {
        id: lbl
        anchors.centerIn: parent
        text: badge.label
        font.family: theme.monoFont
        font.pixelSize: theme.fontPx(10)
        font.bold: true
        font.letterSpacing: 0.6
        color: badge.tint
    }
}
