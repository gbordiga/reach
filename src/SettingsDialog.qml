import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "settingsDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    padding: 0
    topPadding: 0
    bottomPadding: 0
    leftPadding: 0
    rightPadding: 0
    Material.roundedScale: theme.radius
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.28)
        border.width: 1
        radius: theme.radius
    }

    property string defaultProtocol: "ssh"
    property string sshCredMode: "inherit"
    property string rdpCredMode: "inherit"
    property string vncCredMode: "inherit"

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color dividerColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)
    readonly property color borderColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.18 : 0.22)
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.65 : 0.62)
    readonly property color cardBg: theme.colors.lighter_background || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.035 : 0.045)
    readonly property color subtleBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.05 : 0.06)
    readonly property color warnColor: theme.colors.yellow || "#e5a00d"

    component SectionCard: Rectangle {
        id: card
        property string sectionIcon: ""
        property string sectionProtocol: ""
        property string sectionTitle: ""
        default property alias bodyData: cardCol.data
        property alias headerRight: headerRightSlot.data

        Layout.fillWidth: true
        implicitHeight: outerCol.implicitHeight + 24
        radius: Math.min(8, theme.radius)
        color: dlg.cardBg
        border.width: 1
        border.color: dlg.borderColor

        ColumnLayout {
            id: outerCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 12
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                ProtocolBadge {
                    visible: card.sectionProtocol !== ""
                    protocol: card.sectionProtocol !== "" ? card.sectionProtocol : "ssh"
                    Layout.alignment: Qt.AlignVCenter
                }

                IconGlyph {
                    visible: card.sectionProtocol === "" && card.sectionIcon !== ""
                    name: card.sectionIcon
                    size: 13
                    color: theme.accent
                    Layout.alignment: Qt.AlignVCenter
                }

                Label {
                    text: card.sectionTitle
                    font.pixelSize: 10
                    font.bold: true
                    font.letterSpacing: 1.0
                    color: dlg.mutedColor
                    Layout.alignment: Qt.AlignVCenter
                }

                Item { Layout.fillWidth: true }

                RowLayout {
                    id: headerRightSlot
                    spacing: 6
                    Layout.alignment: Qt.AlignVCenter
                }
            }

            ColumnLayout {
                id: cardCol
                Layout.fillWidth: true
                spacing: 10
            }
        }
    }

    component OptionTile: Rectangle {
        id: tile
        property string iconName: ""
        property string labelText: ""
        property bool checked: false
        property bool warnWhenChecked: false
        signal toggled()

        readonly property color activeTint: warnWhenChecked ? dlg.warnColor : theme.accent

        Layout.fillWidth: true
        implicitHeight: 38
        radius: Math.min(6, theme.radius)
        color: checked
            ? Qt.rgba(activeTint.r, activeTint.g, activeTint.b, 0.14)
            : (tileMouse.containsMouse ? dlg.subtleBg : Qt.rgba(theme.background.r, theme.background.g, theme.background.b, 0.55))
        border.width: 1
        border.color: checked
            ? Qt.rgba(activeTint.r, activeTint.g, activeTint.b, 0.55)
            : (tile.activeFocus ? theme.accent : dlg.borderColor)

        activeFocusOnTab: true
        Accessible.role: Accessible.CheckBox
        Accessible.name: labelText
        Accessible.checked: checked

        Keys.onSpacePressed: function(ev) { ev.accepted = true; toggled() }
        Keys.onReturnPressed: function(ev) { ev.accepted = true; toggled() }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 8

            IconGlyph {
                name: tile.iconName
                size: 13
                color: tile.checked ? tile.activeTint : dlg.mutedColor
                Layout.alignment: Qt.AlignVCenter
            }

            Label {
                Layout.fillWidth: true
                text: tile.labelText
                font.pixelSize: 12
                font.bold: tile.checked
                color: tile.checked ? theme.foreground : dlg.mutedColor
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
                Layout.alignment: Qt.AlignVCenter
            }

            Rectangle {
                implicitWidth: 16
                implicitHeight: 16
                radius: Math.min(4, theme.radius)
                color: tile.checked ? tile.activeTint : "transparent"
                border.width: 1
                border.color: tile.checked ? tile.activeTint : dlg.borderColor
                Layout.alignment: Qt.AlignVCenter

                IconGlyph {
                    anchors.centerIn: parent
                    visible: tile.checked
                    name: "check"
                    size: 11
                    color: tile.warnWhenChecked ? "#141416" : theme.accentForeground
                }
            }
        }

        MouseArea {
            id: tileMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                tile.forceActiveFocus()
                tile.toggled()
            }
        }
    }

    function syncFromDefaults() {
        const d = backend.connectionDefaults
        defaultProtocol = d.defaultProtocol || "ssh"
        precheckTile.checked = d.precheckEnabled !== false
        timeoutField.text = String(d.probeTimeoutMs || 1500)

        rdpPortField.text = String(d.rdpPort || 3389)
        rdpCredMode = d.rdpCredentialMode || "inherit"
        rdpFullscreenTile.checked = !!d.rdpFullscreen
        rdpDynamicResTile.checked = d.rdpDynamicRes !== false
        rdpAudioTile.checked = !!d.rdpAudio
        rdpIgnoreCertTile.checked = !!d.rdpIgnoreCert

        sshPortField.text = String(d.sshPort || 22)
        sshCredMode = d.sshCredentialMode || "inherit"
        sshExtraArgsField.text = d.sshExtraArgs || ""

        vncPortField.text = String(d.vncPort || 5900)
        vncCredMode = d.vncCredentialMode || "inherit"
        vncIgnoreCertTile.checked = !!d.vncIgnoreCert

        webUseTlsTile.checked = d.webUseTls !== false
        webIgnoreCertTile.checked = !!d.webIgnoreCert
    }

    function openSettings() {
        syncFromDefaults()
        open()
    }

    function parseBoundedInt(text, minVal, maxVal, fallback) {
        const parsed = parseInt(text.trim(), 10)
        if (isNaN(parsed))
            return fallback
        return Math.max(minVal, Math.min(maxVal, parsed))
    }

    function submit() {
        backend.updateConnectionDefaults({
            defaultProtocol: defaultProtocol,
            precheckEnabled: precheckTile.checked,
            probeTimeoutMs: parseBoundedInt(timeoutField.text, 200, 15000, 1500),
            rdpPort: parseBoundedInt(rdpPortField.text, 1, 65535, 3389),
            rdpCredentialMode: rdpCredMode,
            rdpFullscreen: rdpFullscreenTile.checked,
            rdpDynamicRes: rdpDynamicResTile.checked,
            rdpAudio: rdpAudioTile.checked,
            rdpIgnoreCert: rdpIgnoreCertTile.checked,
            sshPort: parseBoundedInt(sshPortField.text, 1, 65535, 22),
            sshCredentialMode: sshCredMode,
            sshExtraArgs: sshExtraArgsField.text.trim(),
            vncPort: parseBoundedInt(vncPortField.text, 1, 65535, 5900),
            vncCredentialMode: vncCredMode,
            vncIgnoreCert: vncIgnoreCertTile.checked,
            webUseTls: webUseTlsTile.checked,
            webIgnoreCert: webIgnoreCertTile.checked
        })
        close()
    }

    header: Control {
        padding: 0
        contentItem: ColumnLayout {
            spacing: 0
            LayoutMirroring.enabled: dlg.rightToLeft
            LayoutMirroring.childrenInherit: true

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.rightMargin: 16
                Layout.topMargin: 16
                Layout.bottomMargin: 14
                spacing: 12

                Rectangle {
                    implicitWidth: 32
                    implicitHeight: 32
                    radius: Math.min(6, theme.radius)
                    color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                    border.width: 1
                    border.color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.4)
                    Layout.alignment: Qt.AlignVCenter

                    IconGlyph {
                        anchors.centerIn: parent
                        name: "settings"
                        size: 15
                        color: theme.accent
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Settings")
                        font.pixelSize: 16
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Standard defaults for new hosts and probes")
                        font.pixelSize: theme.fontPx(11)
                        color: dlg.mutedColor
                        elide: Text.ElideRight
                    }
                }

                Button {
                    id: headerCloseBtn
                    flat: true
                    implicitWidth: 32
                    implicitHeight: 32
                    topInset: 0
                    bottomInset: 0
                    padding: 0
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    Accessible.name: qsTr("Close")
                    onClicked: dlg.close()
                    background: Rectangle {
                        radius: Math.min(6, theme.radius)
                        color: headerCloseBtn.hovered ? dlg.subtleBg : "transparent"
                    }
                    contentItem: Item {
                        IconGlyph {
                            anchors.centerIn: parent
                            name: "x"
                            size: 14
                            color: dlg.mutedColor
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: dlg.dividerColor
            }
        }
    }

    contentItem: Flickable {
        id: settingsFlick
        readonly property bool overflowed: contentHeight > height + 1
        readonly property real maxViewport: Overlay.overlay ? Math.max(120, Overlay.overlay.height - 210) : 500
        implicitWidth: 600
        implicitHeight: Math.min(maxViewport, contentHeight)
        contentHeight: settingsCol.implicitHeight + 24
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: settingsCol
            x: 18
            y: 12
            width: settingsFlick.width - 36 - (settingsFlick.overflowed ? 12 : 0)
            spacing: 12

            // Section 1: General & Probe behavior.
            SectionCard {
                sectionIcon: "activity"
                sectionTitle: qsTr("GENERAL")

                headerRight: Row {
                    spacing: 4
                    Repeater {
                        model: [
                            { text: "SSH", value: "ssh" },
                            { text: "RDP", value: "rdp" },
                            { text: "VNC", value: "vnc" },
                            { text: "Web", value: "web" }
                        ]
                        delegate: Rectangle {
                            id: defProtoPill
                            required property var modelData
                            readonly property bool active: dlg.defaultProtocol === modelData.value
                            readonly property color protoColor: {
                                switch (modelData.value) {
                                case "ssh": return theme.colors.green || theme.accent
                                case "rdp": return theme.colors.blue || theme.accent
                                case "vnc": return theme.colors.magenta || theme.accent
                                default: return theme.colors.cyan || theme.accent
                                }
                            }
                            implicitWidth: defPillLbl.implicitWidth + 16
                            implicitHeight: 24
                            radius: Math.min(4, theme.radius)
                            color: active
                                ? Qt.rgba(protoColor.r, protoColor.g, protoColor.b, 0.20)
                                : (defPillMouse.containsMouse ? dlg.subtleBg : "transparent")
                            border.width: 1
                            border.color: active
                                ? Qt.rgba(protoColor.r, protoColor.g, protoColor.b, 0.65)
                                : dlg.borderColor

                            Label {
                                id: defPillLbl
                                anchors.centerIn: parent
                                text: defProtoPill.modelData.text
                                font.pixelSize: 10
                                font.bold: true
                                color: defProtoPill.active ? defProtoPill.protoColor : dlg.mutedColor
                            }
                            MouseArea {
                                id: defPillMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: dlg.defaultProtocol = defProtoPill.modelData.value
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    OptionTile {
                        id: precheckTile
                        iconName: "activity"
                        labelText: qsTr("Pre-check reachability before launch")
                        onToggled: checked = !checked
                    }

                    TextField {
                        id: timeoutField
                        Layout.preferredWidth: 158
                        font.family: theme.monoFont
                        placeholderText: qsTr("Timeout (ms)")
                        inputMethodHints: Qt.ImhDigitsOnly
                        Accessible.name: qsTr("Timeout (ms)")
                        onAccepted: dlg.submit()
                    }
                }
            }

            // Section 2: Standard RDP connection defaults.
            SectionCard {
                sectionProtocol: "rdp"
                sectionTitle: qsTr("RDP DEFAULTS")

                headerRight: ComboBox {
                    id: rdpCredCombo
                    Layout.preferredWidth: 220
                    Layout.preferredHeight: 32
                    font.pixelSize: 12
                    Material.roundedScale: theme.radius
                    textRole: "text"
                    valueRole: "value"
                    currentIndex: Math.max(0, ["inherit", "custom", "none"].indexOf(dlg.rdpCredMode))
                    model: [
                        { text: qsTr("Inherit (group / workspace)"), value: "inherit" },
                        { text: qsTr("Custom override"), value: "custom" },
                        { text: qsTr("Prompt on connect"), value: "none" }
                    ]
                    onActivated: dlg.rdpCredMode = currentValue
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    IconGlyph { name: "server"; size: 13; color: dlg.mutedColor; Layout.alignment: Qt.AlignVCenter }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Default port")
                        font.pixelSize: 12
                        color: dlg.mutedColor
                    }
                    TextField {
                        id: rdpPortField
                        objectName: "settingsRdpPortField"
                        Layout.preferredWidth: 100
                        font.family: theme.monoFont
                        placeholderText: qsTr("Port")
                        inputMethodHints: Qt.ImhDigitsOnly
                        onAccepted: dlg.submit()
                    }
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 8
                    rowSpacing: 8

                    OptionTile {
                        id: rdpFullscreenTile
                        objectName: "settingsRdpFullscreenTile"
                        iconName: "layers"
                        labelText: qsTr("Fullscreen")
                        onToggled: checked = !checked
                    }

                    OptionTile {
                        id: rdpDynamicResTile
                        objectName: "settingsRdpDynamicResTile"
                        iconName: "refresh"
                        labelText: qsTr("Dynamic resolution")
                        onToggled: checked = !checked
                    }

                    OptionTile {
                        id: rdpAudioTile
                        objectName: "settingsRdpAudioTile"
                        iconName: "activity"
                        labelText: qsTr("Audio")
                        onToggled: checked = !checked
                    }

                    OptionTile {
                        id: rdpIgnoreCertTile
                        objectName: "settingsRdpIgnoreCertTile"
                        iconName: "alert"
                        labelText: qsTr("Ignore certificate errors")
                        warnWhenChecked: true
                        onToggled: checked = !checked
                    }
                }
            }

            // Section 3: Standard SSH connection defaults.
            SectionCard {
                sectionProtocol: "ssh"
                sectionTitle: qsTr("SSH DEFAULTS")

                headerRight: ComboBox {
                    Layout.preferredWidth: 220
                    Layout.preferredHeight: 32
                    font.pixelSize: 12
                    Material.roundedScale: theme.radius
                    textRole: "text"
                    valueRole: "value"
                    currentIndex: Math.max(0, ["inherit", "custom", "none"].indexOf(dlg.sshCredMode))
                    model: [
                        { text: qsTr("Inherit (group / workspace)"), value: "inherit" },
                        { text: qsTr("Custom override"), value: "custom" },
                        { text: qsTr("Prompt on connect"), value: "none" }
                    ]
                    onActivated: dlg.sshCredMode = currentValue
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    TextField {
                        id: sshExtraArgsField
                        Layout.fillWidth: true
                        font.family: theme.monoFont
                        placeholderText: qsTr("Extra SSH args (e.g. -J bastion)")
                        onAccepted: dlg.submit()
                    }

                    TextField {
                        id: sshPortField
                        Layout.preferredWidth: 100
                        font.family: theme.monoFont
                        placeholderText: qsTr("Port")
                        inputMethodHints: Qt.ImhDigitsOnly
                        onAccepted: dlg.submit()
                    }
                }
            }

            // Section 4: Standard VNC & Web defaults.
            SectionCard {
                sectionProtocol: "vnc"
                sectionTitle: qsTr("VNC & WEB DEFAULTS")

                headerRight: ComboBox {
                    Layout.preferredWidth: 220
                    Layout.preferredHeight: 32
                    font.pixelSize: 12
                    Material.roundedScale: theme.radius
                    textRole: "text"
                    valueRole: "value"
                    currentIndex: Math.max(0, ["inherit", "custom", "none"].indexOf(dlg.vncCredMode))
                    model: [
                        { text: qsTr("Inherit (group / workspace)"), value: "inherit" },
                        { text: qsTr("Custom override"), value: "custom" },
                        { text: qsTr("Prompt on connect"), value: "none" }
                    ]
                    onActivated: dlg.vncCredMode = currentValue
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    IconGlyph { name: "server"; size: 13; color: dlg.mutedColor; Layout.alignment: Qt.AlignVCenter }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("VNC default port")
                        font.pixelSize: 12
                        color: dlg.mutedColor
                    }
                    TextField {
                        id: vncPortField
                        Layout.preferredWidth: 100
                        font.family: theme.monoFont
                        placeholderText: qsTr("Port")
                        inputMethodHints: Qt.ImhDigitsOnly
                        onAccepted: dlg.submit()
                    }
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 8
                    rowSpacing: 8

                    OptionTile {
                        id: vncIgnoreCertTile
                        iconName: "alert"
                        labelText: qsTr("Ignore certificate errors")
                        warnWhenChecked: true
                        onToggled: checked = !checked
                    }

                    OptionTile {
                        id: webUseTlsTile
                        iconName: "lock"
                        labelText: qsTr("Use HTTPS")
                        onToggled: checked = !checked
                    }

                    OptionTile {
                        id: webIgnoreCertTile
                        Layout.columnSpan: 2
                        iconName: "alert"
                        labelText: qsTr("Web: Ignore certificate errors")
                        warnWhenChecked: true
                        onToggled: checked = !checked
                    }
                }
            }
        }
    }

    footer: Control {
        padding: 0
        contentItem: ColumnLayout {
            spacing: 0
            LayoutMirroring.enabled: dlg.rightToLeft
            LayoutMirroring.childrenInherit: true

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: dlg.dividerColor
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                Layout.topMargin: 12
                Layout.bottomMargin: 14
                spacing: 8

                Button {
                    id: resetBtn
                    objectName: "settingsResetButton"
                    text: qsTr("Reset defaults")
                    flat: true
                    implicitHeight: 36
                    topInset: 0
                    bottomInset: 0
                    verticalPadding: 0
                    leftPadding: 12
                    rightPadding: 12
                    Material.roundedScale: theme.radius
                    onClicked: {
                        backend.resetConnectionDefaults()
                        dlg.syncFromDefaults()
                    }
                    contentItem: RowLayout {
                        spacing: 6
                        IconGlyph { name: "refresh"; size: 12; color: dlg.mutedColor; Layout.alignment: Qt.AlignVCenter }
                        Label {
                            text: resetBtn.text
                            font.pixelSize: 12
                            color: dlg.mutedColor
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                Button {
                    id: cancelBtn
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
                        text: cancelBtn.text
                        font.pixelSize: 13
                        color: theme.foreground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }

                Button {
                    id: saveBtn
                    objectName: "settingsSaveButton"
                    text: qsTr("Save")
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
                        opacity: saveBtn.down ? 0.84 : (saveBtn.hovered ? 0.92 : 1.0)
                    }
                    contentItem: RowLayout {
                        spacing: 6
                        IconGlyph { name: "check"; size: 13; color: theme.accentForeground; Layout.alignment: Qt.AlignVCenter }
                        Label {
                            text: saveBtn.text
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
