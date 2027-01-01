import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// Qt's Material ToolTip hardcodes Material.theme: Dark and a fixed grey
// tooltipColor, ignoring both Windows light/dark colors and Omarchy themes.
// Styling the shared ToolTip instance keeps every attached ToolTip.* aligned
// with the active `theme`.
Item {
    id: root
    width: 0
    height: 0
    visible: false

    Component {
        id: bgComp
        Rectangle {
            objectName: "uplinkToolTipBg"
            color: theme.colors.lighter_background || theme.background
            border.width: 1
            border.color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b,
                                  Qt.platform.os === "windows" ? 0.12 : (theme.light ? 0.22 : 0.26))
            radius: Math.min(6, theme.radius)
            opacity: 1.0
        }
    }

    Component {
        id: contentComp
        Text {
            objectName: "uplinkToolTipText"
            required property var control
            text: control ? control.text : ""
            font.family: control ? control.font.family : ""
            font.pixelSize: theme.fontPx(11)
            wrapMode: Text.Wrap
            color: theme.foreground
        }
    }

    Component.onCompleted: {
        const tip = ToolTip.toolTip
        if (!tip)
            return
        if (tip.background && tip.background.objectName === "uplinkToolTipBg")
            return
        tip.Material.theme = Qt.binding(() => theme.light ? Material.Light : Material.Dark)
        tip.Material.foreground = Qt.binding(() => theme.foreground)
        tip.Material.background = Qt.binding(() => theme.colors.lighter_background || theme.background)
        tip.padding = Qt.binding(() => theme.spacePx(6))
        tip.horizontalPadding = Qt.binding(() => theme.spacePx(10))
        tip.verticalPadding = Qt.binding(() => theme.spacePx(5))
        const host = tip.background ? tip.background.parent : null
        tip.background = bgComp.createObject(host)
        tip.contentItem = contentComp.createObject(host, { control: tip })
    }
}
