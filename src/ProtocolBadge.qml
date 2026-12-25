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
        case "vmware": return "VM"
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
        case "vmware": return theme.colors.magenta || theme.accent
        case "ssh-key": return theme.colors.green || theme.accent
        case "password": return theme.colors.blue || theme.accent
        case "user": return theme.colors.cyan || theme.accent
        default: return theme.accent
        }
    }

    implicitWidth: Math.max(compact ? 40 : 48, lbl.implicitWidth + (compact ? 12 : 16))
    implicitHeight: compact ? 20 : 22
    radius: Math.min(4, theme.radius)
    color: Qt.rgba(tint.r, tint.g, tint.b, theme.light ? 0.14 : 0.22)
    border.width: 1
    border.color: Qt.rgba(tint.r, tint.g, tint.b, theme.light ? 0.35 : 0.45)

    Label {
        id: lbl
        anchors.centerIn: parent
        text: badge.label
        font.pixelSize: badge.compact ? 9 : 10
        font.bold: true
        font.letterSpacing: 0.6
        color: badge.tint
    }
}
