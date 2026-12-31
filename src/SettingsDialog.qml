import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "settingsDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    Overlay.modal: Rectangle { color: theme.light ? Qt.rgba(0, 0, 0, 0.30) : Qt.rgba(0, 0, 0, 0.58) }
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

    property int activeTab: 0
    property string defaultProtocol: "ssh"
    property string sshCredMode: "inherit"
    property string rdpCredMode: "inherit"
    property string vncCredMode: "inherit"

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color dividerColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, Qt.platform.os === "windows" ? (theme.light ? 0.07 : 0.08) : 0.12)
    readonly property color borderColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, Qt.platform.os === "windows" ? 0.10 : (theme.light ? 0.18 : 0.22))
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.65 : 0.60)
    readonly property color sidebarBg: theme.colors.lighter_background || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.03 : 0.04)
    readonly property color subtleBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.05 : 0.07)
    readonly property color fieldBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.03 : 0.055)
    readonly property color warnColor: theme.colors.yellow || "#e5a00d"
    readonly property color okColor: theme.colors.green || "#2ea043"
    readonly property color errColor: theme.colors.red || "#e5534b"

    readonly property var credModeModel: [
        { text: qsTr("Inherit (group / workspace)"), value: "inherit" },
        { text: qsTr("Custom override"), value: "custom" },
        { text: qsTr("Prompt on connect"), value: "none" }
    ]

    readonly property var tabMeta: [
        { key: "general", title: qsTr("General"), subtitle: qsTr("Default protocol and reachability probes"), icon: "settings", proto: "" },
        { key: "rdp", title: "RDP", subtitle: qsTr("Default options for new Remote Desktop hosts"), icon: "", proto: "rdp" },
        { key: "ssh", title: "SSH", subtitle: qsTr("Default port, credentials, and CLI flags for SSH hosts"), icon: "", proto: "ssh" },
        { key: "vnc", title: "VNC", subtitle: qsTr("Default port and authentication for VNC hosts"), icon: "", proto: "vnc" },
        { key: "web", title: "Web", subtitle: qsTr("Default TLS behavior for browser consoles"), icon: "", proto: "web" }
    ]

    function protoColor(proto) {
        switch (proto) {
        case "ssh": return theme.colors.green || theme.accent
        case "rdp": return theme.colors.blue || theme.accent
        case "vnc": return theme.colors.orange || theme.accent
        case "web": return theme.colors.cyan || theme.accent
        default: return theme.accent
        }
    }

    // Scoped keyboard shortcuts while Settings is open.
    Shortcut { sequence: "Ctrl+1"; enabled: dlg.opened; onActivated: dlg.activeTab = 0 }
    Shortcut { sequence: "Ctrl+2"; enabled: dlg.opened; onActivated: dlg.activeTab = 1 }
    Shortcut { sequence: "Ctrl+3"; enabled: dlg.opened; onActivated: dlg.activeTab = 2 }
    Shortcut { sequence: "Ctrl+4"; enabled: dlg.opened; onActivated: dlg.activeTab = 3 }
    Shortcut { sequence: "Ctrl+5"; enabled: dlg.opened; onActivated: dlg.activeTab = 4 }
    Shortcut { sequence: "Ctrl+S"; enabled: dlg.opened; onActivated: dlg.submit() }

    component CategoryButton: Rectangle {
        id: cat
        property int tabIndex: 0
        property string labelText: ""
        property string iconName: ""
        property string protocol: ""
        readonly property bool active: dlg.activeTab === tabIndex
        readonly property color tint: protocol !== "" ? dlg.protoColor(protocol) : theme.accent

        Layout.fillWidth: true
        implicitHeight: 36
        radius: Math.min(6, theme.radius)
        color: active
            ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, theme.light ? 0.14 : 0.20)
            : (catMouse.containsMouse ? dlg.subtleBg : "transparent")
        border.width: cat.activeFocus ? 1 : 0
        border.color: theme.accent

        activeFocusOnTab: true
        Accessible.role: Accessible.PageTab
        Accessible.name: labelText

        Keys.onSpacePressed: function(ev) { ev.accepted = true; dlg.activeTab = cat.tabIndex }
        Keys.onReturnPressed: function(ev) { ev.accepted = true; dlg.activeTab = cat.tabIndex }

        Rectangle {
            visible: cat.active
            width: 3
            height: 16
            radius: Math.min(2, theme.radius)
            color: cat.tint
            anchors.left: parent.left
            anchors.leftMargin: 3
            anchors.verticalCenter: parent.verticalCenter
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 10
            spacing: 10

            Rectangle {
                visible: cat.protocol !== ""
                implicitWidth: 8
                implicitHeight: 8
                radius: 4
                color: cat.tint
                opacity: cat.active ? 1.0 : 0.72
                Layout.alignment: Qt.AlignVCenter
            }

            IconGlyph {
                visible: cat.protocol === "" && cat.iconName !== ""
                name: cat.iconName
                size: 14
                color: cat.active ? theme.accent : dlg.mutedColor
                Layout.alignment: Qt.AlignVCenter
            }

            Label {
                Layout.fillWidth: true
                text: cat.labelText
                font.pixelSize: theme.fontPx(12)
                font.bold: cat.active
                color: cat.active ? theme.foreground : dlg.mutedColor
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }

            Label {
                visible: catMouse.containsMouse || cat.active
                text: "^" + (cat.tabIndex + 1)
                font.family: theme.monoFont
                font.pixelSize: theme.fontPx(10)
                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, cat.active ? 0.55 : 0.35)
                Layout.alignment: Qt.AlignVCenter
            }
        }

        MouseArea {
            id: catMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                dlg.activeTab = cat.tabIndex
            }
        }
    }

    component SettingRow: ColumnLayout {
        id: row
        property string title: ""
        property string description: ""
        property bool showDivider: true
        default property alias controlData: controlSlot.data

        Layout.fillWidth: true
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 11
            Layout.bottomMargin: 11
            spacing: 16

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Layout.alignment: Qt.AlignVCenter

                Label {
                    Layout.fillWidth: true
                    text: row.title
                    font.pixelSize: theme.fontPx(12)
                    font.weight: Font.Medium
                    color: theme.foreground
                    wrapMode: Text.WordWrap
                }

                Label {
                    Layout.fillWidth: true
                    visible: row.description !== ""
                    text: row.description
                    font.pixelSize: theme.fontPx(11)
                    color: dlg.mutedColor
                    wrapMode: Text.WordWrap
                }
            }

            RowLayout {
                id: controlSlot
                spacing: 6
                Layout.alignment: Qt.AlignVCenter
            }
        }

        Rectangle {
            visible: row.showDivider
            Layout.fillWidth: true
            implicitHeight: 1
            color: dlg.dividerColor
        }
    }

    component ToggleSwitch: Item {
        id: sw
        property bool checked: false
        property bool warnWhenChecked: false
        property bool interactive: true
        property string accessibleLabel: ""
        signal toggled()

        readonly property color activeTint: warnWhenChecked ? dlg.warnColor : theme.accent

        implicitWidth: 40
        implicitHeight: 22
        opacity: interactive ? 1.0 : 0.45
        activeFocusOnTab: interactive
        Accessible.role: Accessible.CheckBox
        Accessible.name: accessibleLabel
        Accessible.checked: checked

        Keys.onSpacePressed: function(ev) { if (!interactive) return; ev.accepted = true; toggled() }
        Keys.onReturnPressed: function(ev) { if (!interactive) return; ev.accepted = true; toggled() }

        Rectangle {
            anchors.fill: parent
            radius: Math.min(11, theme.radius > 0 ? 11 : 0)
            color: sw.checked
                ? sw.activeTint
                : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.16 : 0.22)
            border.width: sw.activeFocus ? 1.5 : 0
            border.color: theme.foreground

            Behavior on color { ColorAnimation { duration: 120 } }

            Rectangle {
                width: 16
                height: 16
                radius: Math.min(8, theme.radius > 0 ? 8 : 0)
                y: 3
                x: {
                    const pad = 3
                    const targetLeft = sw.checked ? (sw.width - width - pad) : pad
                    return dlg.rightToLeft ? (sw.width - width - targetLeft) : targetLeft
                }
                color: sw.checked
                    ? (sw.warnWhenChecked ? "#141416" : theme.accentForeground)
                    : (theme.light ? "#ffffff" : theme.foreground)

                Behavior on x { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
            }
        }

        MouseArea {
            anchors.fill: parent
            enabled: sw.interactive
            hoverEnabled: sw.interactive
            cursorShape: sw.interactive ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: {
                sw.forceActiveFocus()
                sw.toggled()
            }
        }
    }

    component InlineInput: Rectangle {
        id: box
        property alias text: input.text
        property string placeholder: ""
        property string suffix: ""
        property bool digitsOnly: false
        property bool mono: true
        property string accessibleLabel: ""
        property int fieldWidth: 108
        signal accepted()

        Layout.preferredWidth: fieldWidth
        implicitHeight: 34
        radius: Math.min(6, theme.radius)
        color: dlg.fieldBg
        border.width: input.activeFocus ? 1.5 : 1
        border.color: input.activeFocus ? theme.accent : dlg.borderColor

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 6
            LayoutMirroring.enabled: false

            TextInput {
                id: input
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                color: theme.foreground
                selectionColor: theme.colors.selection || theme.accent
                selectedTextColor: theme.foreground
                font.family: box.mono ? theme.monoFont : dlg.font.family
                font.pixelSize: theme.fontPx(12)
                horizontalAlignment: box.digitsOnly ? Text.AlignRight : Text.AlignLeft
                selectByMouse: true
                clip: true
                inputMethodHints: box.digitsOnly ? Qt.ImhDigitsOnly : Qt.ImhNone
                validator: box.digitsOnly ? digitsValidator : null
                Accessible.name: box.accessibleLabel
                onAccepted: box.accepted()

                IntValidator {
                    id: digitsValidator
                    bottom: 0
                    top: 99999
                }

                Text {
                    anchors.fill: parent
                    visible: input.text === "" && box.placeholder !== ""
                    text: box.placeholder
                    color: dlg.mutedColor
                    font: input.font
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: input.horizontalAlignment
                    elide: Text.ElideRight
                }
            }

            Label {
                visible: box.suffix !== ""
                text: box.suffix
                font.family: theme.monoFont
                font.pixelSize: theme.fontPx(11)
                color: dlg.mutedColor
                Layout.alignment: Qt.AlignVCenter
            }
        }
    }

    component CredModeCombo: ComboBox {
        property string selectedMode: "inherit"
        Layout.preferredWidth: 256
        Layout.preferredHeight: 34
        font.pixelSize: theme.fontPx(12)
        Material.roundedScale: theme.radius
        textRole: "text"
        valueRole: "value"
        model: dlg.credModeModel
        function syncMode() {
            currentIndex = Math.max(0, ["inherit", "custom", "none"].indexOf(selectedMode))
        }
        onSelectedModeChanged: syncMode()
        onModelChanged: Qt.callLater(syncMode)
        Component.onCompleted: syncMode()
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
        if (typeof omarchyPlugin !== "undefined" && omarchyPlugin)
            omarchyPlugin.refresh()
        open()
    }

    function openSettingsTab(tabIndex) {
        if (tabIndex !== undefined && tabIndex >= 0 && tabIndex < tabMeta.length)
            activeTab = tabIndex
        openSettings()
    }

    function parseBoundedInt(text, minVal, maxVal, fallback) {
        const parsed = parseInt(String(text).trim(), 10)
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
                Layout.rightMargin: 14
                Layout.topMargin: 14
                Layout.bottomMargin: 12
                spacing: 12

                Rectangle {
                    implicitWidth: 30
                    implicitHeight: 30
                    radius: Math.min(6, theme.radius)
                    color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)
                    border.width: 1
                    border.color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.35)
                    Layout.alignment: Qt.AlignVCenter

                    IconGlyph {
                        anchors.centerIn: parent
                        name: "settings"
                        size: 14
                        color: theme.accent
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Settings")
                        font.pixelSize: theme.fontPx(15)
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
                    implicitWidth: 30
                    implicitHeight: 30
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

    contentItem: Item {
        id: bodyContainer
        implicitWidth: Overlay.overlay ? Math.min(700, Math.max(540, Overlay.overlay.width - 48)) : 680
        implicitHeight: {
            const cap = Overlay.overlay ? Math.max(240, Overlay.overlay.height - 200) : 420
            return Math.min(cap, 412)
        }
        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            id: bodyRow
            anchors.fill: parent
            spacing: 0

        // Left category sidebar.
        Rectangle {
            Layout.preferredWidth: 168
            Layout.fillHeight: true
            color: dlg.sidebarBg

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 4

                CategoryButton { tabIndex: 0; labelText: qsTr("General"); iconName: "settings" }
                CategoryButton { tabIndex: 1; labelText: "RDP"; protocol: "rdp" }
                CategoryButton { tabIndex: 2; labelText: "SSH"; protocol: "ssh" }
                CategoryButton { tabIndex: 3; labelText: "VNC"; protocol: "vnc" }
                CategoryButton { tabIndex: 4; labelText: "Web"; protocol: "web" }

                Item { Layout.fillHeight: true }

                Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: 6
                    Layout.rightMargin: 6
                    Layout.bottomMargin: 2
                    text: "Ctrl+1–5 · Ctrl+S"
                    font.family: theme.monoFont
                    font.pixelSize: theme.fontPx(10)
                    color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.45)
                }
            }
        }

        Rectangle {
            Layout.preferredWidth: 1
            Layout.fillHeight: true
            color: dlg.dividerColor
        }

        // Right detail pane.
        Flickable {
            id: detailFlick
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: width
            contentHeight: detailCol.implicitHeight + 28
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            ColumnLayout {
                id: detailCol
                x: 22
                y: 16
                width: detailFlick.width - 44 - (detailFlick.contentHeight > detailFlick.height + 1 ? 10 : 0)
                spacing: 0

                // Active section heading.
                RowLayout {
                    Layout.fillWidth: true
                    Layout.bottomMargin: 6
                    spacing: 10

                    ProtocolBadge {
                        visible: dlg.tabMeta[dlg.activeTab].proto !== ""
                        protocol: dlg.tabMeta[dlg.activeTab].proto !== "" ? dlg.tabMeta[dlg.activeTab].proto : "ssh"
                        compact: true
                        Layout.alignment: Qt.AlignVCenter
                    }

                    IconGlyph {
                        visible: dlg.tabMeta[dlg.activeTab].proto === ""
                        name: dlg.tabMeta[dlg.activeTab].icon
                        size: 15
                        color: theme.accent
                        Layout.alignment: Qt.AlignVCenter
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1

                        Label {
                            Layout.fillWidth: true
                            text: dlg.tabMeta[dlg.activeTab].title
                            font.pixelSize: theme.fontPx(15)
                            font.bold: true
                        }

                        Label {
                            Layout.fillWidth: true
                            text: dlg.tabMeta[dlg.activeTab].subtitle
                            font.pixelSize: theme.fontPx(11)
                            color: dlg.mutedColor
                            elide: Text.ElideRight
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    implicitHeight: 1
                    color: dlg.dividerColor
                }

                // Tab 0: General
                ColumnLayout {
                    visible: dlg.activeTab === 0
                    Layout.fillWidth: true
                    spacing: 0

                    SettingRow {
                        title: qsTr("Default protocol")
                        description: qsTr("Pre-selected when adding a new host")

                        Row {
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
                                    readonly property color tint: dlg.protoColor(modelData.value)
                                    implicitWidth: defPillLbl.implicitWidth + 16
                                    implicitHeight: 28
                                    radius: Math.min(5, theme.radius)
                                    color: active
                                        ? Qt.rgba(tint.r, tint.g, tint.b, theme.light ? 0.16 : 0.22)
                                        : (defPillMouse.containsMouse ? dlg.subtleBg : "transparent")
                                    border.width: 1
                                    border.color: active
                                        ? Qt.rgba(tint.r, tint.g, tint.b, 0.65)
                                        : dlg.borderColor

                                    Label {
                                        id: defPillLbl
                                        anchors.centerIn: parent
                                        text: defProtoPill.modelData.text
                                        font.family: theme.monoFont
                                        font.pixelSize: theme.fontPx(10)
                                        font.bold: true
                                        color: defProtoPill.active ? defProtoPill.tint : dlg.mutedColor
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
                    }

                    SettingRow {
                        title: qsTr("Pre-check reachability before launch")
                        description: qsTr("Warn before connecting if the TCP port does not respond")

                        ToggleSwitch {
                            id: precheckTile
                            accessibleLabel: qsTr("Pre-check reachability before launch")
                            onToggled: checked = !checked
                        }
                    }

                    SettingRow {
                        title: qsTr("Probe timeout")
                        description: qsTr("Wait time per host check (200–15000 ms)")
                        showDivider: false

                        InlineInput {
                            id: timeoutField
                            fieldWidth: 108
                            digitsOnly: true
                            suffix: "ms"
                            accessibleLabel: qsTr("Probe timeout")
                            onAccepted: dlg.submit()
                        }
                    }

                    // Desktop integration card: Omarchy bar widget.
                    RowLayout {
                        visible: omarchyPlugin.hasOmarchy
                        Layout.fillWidth: true
                        Layout.topMargin: 18
                        Layout.bottomMargin: 8
                        spacing: 8

                        IconGlyph {
                            name: "layers"
                            size: 13
                            color: theme.accent
                            Layout.alignment: Qt.AlignVCenter
                        }

                        Label {
                            text: qsTr("Omarchy bar widget")
                            font.pixelSize: theme.fontPx(12)
                            font.bold: true
                            color: theme.foreground
                            Layout.alignment: Qt.AlignVCenter
                        }

                        Item { Layout.fillWidth: true }

                        // Live status pill.
                        Rectangle {
                            id: pluginStatusPill
                            objectName: "pluginStatusPill"
                            readonly property bool busyState: omarchyPlugin.busy
                            readonly property bool enabledState: omarchyPlugin.enabled
                            readonly property bool missingBundle: omarchyPlugin.hasOmarchy && !omarchyPlugin.bundleFound
                            readonly property color tint: busyState
                                ? theme.accent
                                : (enabledState
                                    ? dlg.okColor
                                    : (missingBundle ? dlg.warnColor : dlg.mutedColor))
                            implicitWidth: pluginStatusRow.implicitWidth + 14
                            implicitHeight: 20
                            radius: Math.min(10, theme.radius > 0 ? 10 : 0)
                            color: Qt.rgba(tint.r, tint.g, tint.b, theme.light ? 0.12 : 0.16)
                            border.width: 1
                            border.color: Qt.rgba(tint.r, tint.g, tint.b, 0.35)

                            RowLayout {
                                id: pluginStatusRow
                                anchors.centerIn: parent
                                spacing: 5

                                Rectangle {
                                    width: 6
                                    height: 6
                                    radius: 3
                                    color: pluginStatusPill.tint

                                    SequentialAnimation on opacity {
                                        running: omarchyPlugin.busy
                                        loops: Animation.Infinite
                                        NumberAnimation { from: 1.0; to: 0.25; duration: 480; easing.type: Easing.InOutSine }
                                        NumberAnimation { from: 0.25; to: 1.0; duration: 480; easing.type: Easing.InOutSine }
                                    }
                                }

                                Label {
                                    text: omarchyPlugin.busy
                                        ? qsTr("Updating…")
                                        : (omarchyPlugin.enabled
                                            ? qsTr("Active")
                                            : (!omarchyPlugin.hasOmarchy
                                                ? qsTr("Unavailable")
                                                : (!omarchyPlugin.bundleFound
                                                    ? qsTr("Bundle missing")
                                                    : qsTr("Disabled"))))
                                    font.family: theme.monoFont
                                    font.pixelSize: theme.fontPx(10)
                                    font.weight: Font.Medium
                                    color: pluginStatusPill.tint
                                }
                            }
                        }
                    }

                    Rectangle {
                        id: pluginCard
                        objectName: "omarchyPluginCard"
                        visible: omarchyPlugin.hasOmarchy
                        Layout.fillWidth: true
                        implicitHeight: pluginCardCol.implicitHeight + 22
                        radius: Math.min(8, theme.radius)
                        color: dlg.subtleBg
                        border.width: 1
                        border.color: omarchyPlugin.error !== ""
                            ? Qt.rgba(dlg.errColor.r, dlg.errColor.g, dlg.errColor.b, 0.45)
                            : dlg.borderColor

                        ColumnLayout {
                            id: pluginCardCol
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            anchors.topMargin: 11
                            anchors.bottomMargin: 11
                            spacing: 0

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Show favorites in the Omarchy bar")
                                        font.pixelSize: theme.fontPx(12)
                                        font.weight: Font.Medium
                                        color: omarchyPlugin.available ? theme.foreground : dlg.mutedColor
                                        wrapMode: Text.WordWrap
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: !omarchyPlugin.hasOmarchy
                                            ? qsTr("Omarchy CLI was not detected on this system")
                                            : (!omarchyPlugin.bundleFound
                                                ? qsTr("Plugin files were not found in the install directory")
                                                : (omarchyPlugin.enabled
                                                    ? qsTr("Favorite hosts from all workspaces are one click away")
                                                    : qsTr("Adds a quick-launch widget for favorite hosts to your bar")))
                                        font.pixelSize: theme.fontPx(11)
                                        color: dlg.mutedColor
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                ToggleSwitch {
                                    id: pluginToggle
                                    objectName: "omarchyPluginToggle"
                                    checked: omarchyPlugin.enabled
                                    interactive: omarchyPlugin.available && !omarchyPlugin.busy
                                    accessibleLabel: qsTr("Show favorites in the Omarchy bar")
                                    onToggled: omarchyPlugin.setEnabled(!omarchyPlugin.enabled, omarchyPlugin.placementSection)
                                }
                            }

                            // Placement selector shown when the widget is enabled.
                            ColumnLayout {
                                visible: omarchyPlugin.available && omarchyPlugin.enabled
                                Layout.fillWidth: true
                                spacing: 0

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.topMargin: 11
                                    Layout.bottomMargin: 11
                                    implicitHeight: 1
                                    color: dlg.dividerColor
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 12

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2

                                        Label {
                                            Layout.fillWidth: true
                                            text: qsTr("Bar position")
                                            font.pixelSize: theme.fontPx(12)
                                            font.weight: Font.Medium
                                            color: theme.foreground
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            text: qsTr("Moves the widget on your Omarchy bar")
                                            font.pixelSize: theme.fontPx(11)
                                            color: dlg.mutedColor
                                        }
                                    }

                                    Row {
                                        spacing: 4
                                        Repeater {
                                            model: [
                                                { text: qsTr("Left"), value: "left" },
                                                { text: qsTr("Center"), value: "center" },
                                                { text: qsTr("Right"), value: "right" }
                                            ]
                                            delegate: Rectangle {
                                                id: posPill
                                                required property var modelData
                                                readonly property bool active: omarchyPlugin.placementSection === modelData.value
                                                implicitWidth: posLbl.implicitWidth + 16
                                                implicitHeight: 26
                                                radius: Math.min(5, theme.radius)
                                                opacity: omarchyPlugin.busy ? 0.55 : 1.0
                                                color: active
                                                    ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, theme.light ? 0.16 : 0.22)
                                                    : (posMouse.containsMouse ? dlg.fieldBg : "transparent")
                                                border.width: 1
                                                border.color: active
                                                    ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.65)
                                                    : dlg.borderColor

                                                Label {
                                                    id: posLbl
                                                    anchors.centerIn: parent
                                                    text: posPill.modelData.text
                                                    font.pixelSize: theme.fontPx(11)
                                                    font.weight: posPill.active ? Font.DemiBold : Font.Normal
                                                    color: posPill.active ? theme.accent : dlg.mutedColor
                                                }

                                                MouseArea {
                                                    id: posMouse
                                                    anchors.fill: parent
                                                    enabled: !omarchyPlugin.busy
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: omarchyPlugin.moveToSection(posPill.modelData.value)
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // Inline error feedback.
                            ColumnLayout {
                                visible: omarchyPlugin.error !== ""
                                Layout.fillWidth: true
                                spacing: 0

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.topMargin: 11
                                    Layout.bottomMargin: 9
                                    implicitHeight: 1
                                    color: Qt.rgba(dlg.errColor.r, dlg.errColor.g, dlg.errColor.b, 0.25)
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    IconGlyph {
                                        name: "alert"
                                        size: 13
                                        color: dlg.errColor
                                        Layout.alignment: Qt.AlignVCenter
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: omarchyPlugin.error
                                        font.pixelSize: theme.fontPx(11)
                                        color: dlg.errColor
                                        wrapMode: Text.WordWrap
                                    }

                                    Button {
                                        flat: true
                                        implicitHeight: 24
                                        topInset: 0
                                        bottomInset: 0
                                        leftPadding: 8
                                        rightPadding: 8
                                        Material.roundedScale: theme.radius
                                        onClicked: omarchyPlugin.clearError()
                                        contentItem: Label {
                                            text: qsTr("Dismiss")
                                            font.pixelSize: theme.fontPx(10)
                                            color: dlg.mutedColor
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Tab 1: RDP
                ColumnLayout {
                    visible: dlg.activeTab === 1
                    Layout.fillWidth: true
                    spacing: 0

                    SettingRow {
                        title: qsTr("Default port")

                        InlineInput {
                            id: rdpPortField
                            objectName: "settingsRdpPortField"
                            fieldWidth: 96
                            digitsOnly: true
                            accessibleLabel: qsTr("Default port")
                            onAccepted: dlg.submit()
                        }
                    }

                    SettingRow {
                        title: qsTr("Credential mode")

                        CredModeCombo {
                            selectedMode: dlg.rdpCredMode
                            onActivated: dlg.rdpCredMode = currentValue
                        }
                    }

                    SettingRow {
                        title: qsTr("Fullscreen")
                        description: qsTr("Open sessions maximized without toolbar")

                        ToggleSwitch {
                            id: rdpFullscreenTile
                            objectName: "settingsRdpFullscreenTile"
                            accessibleLabel: qsTr("Fullscreen")
                            onToggled: checked = !checked
                        }
                    }

                    SettingRow {
                        title: qsTr("Dynamic resolution")
                        description: qsTr("Resize the remote desktop when the window changes")

                        ToggleSwitch {
                            id: rdpDynamicResTile
                            objectName: "settingsRdpDynamicResTile"
                            accessibleLabel: qsTr("Dynamic resolution")
                            onToggled: checked = !checked
                        }
                    }

                    SettingRow {
                        title: qsTr("Audio")
                        description: qsTr("Forward remote sound output to this machine")

                        ToggleSwitch {
                            id: rdpAudioTile
                            objectName: "settingsRdpAudioTile"
                            accessibleLabel: qsTr("Audio")
                            onToggled: checked = !checked
                        }
                    }

                    SettingRow {
                        title: qsTr("Ignore certificate errors")
                        description: qsTr("Bypass TLS certificate verification by default")
                        showDivider: false

                        ToggleSwitch {
                            id: rdpIgnoreCertTile
                            objectName: "settingsRdpIgnoreCertTile"
                            warnWhenChecked: true
                            accessibleLabel: qsTr("Ignore certificate errors")
                            onToggled: checked = !checked
                        }
                    }
                }

                // Tab 2: SSH
                ColumnLayout {
                    visible: dlg.activeTab === 2
                    Layout.fillWidth: true
                    spacing: 0

                    SettingRow {
                        title: qsTr("Default port")

                        InlineInput {
                            id: sshPortField
                            fieldWidth: 96
                            digitsOnly: true
                            accessibleLabel: qsTr("Default port")
                            onAccepted: dlg.submit()
                        }
                    }

                    SettingRow {
                        title: qsTr("Credential mode")

                        CredModeCombo {
                            selectedMode: dlg.sshCredMode
                            onActivated: dlg.sshCredMode = currentValue
                        }
                    }

                    SettingRow {
                        title: qsTr("Extra SSH arguments")
                        description: qsTr("Appended to launched ssh commands")
                        showDivider: false

                        InlineInput {
                            id: sshExtraArgsField
                            fieldWidth: 210
                            digitsOnly: false
                            placeholder: qsTr("e.g. -J bastion")
                            accessibleLabel: qsTr("Extra SSH arguments")
                            onAccepted: dlg.submit()
                        }
                    }
                }

                // Tab 3: VNC
                ColumnLayout {
                    visible: dlg.activeTab === 3
                    Layout.fillWidth: true
                    spacing: 0

                    SettingRow {
                        title: qsTr("Default port")

                        InlineInput {
                            id: vncPortField
                            fieldWidth: 96
                            digitsOnly: true
                            accessibleLabel: qsTr("Default port")
                            onAccepted: dlg.submit()
                        }
                    }

                    SettingRow {
                        title: qsTr("Credential mode")

                        CredModeCombo {
                            selectedMode: dlg.vncCredMode
                            onActivated: dlg.vncCredMode = currentValue
                        }
                    }

                    SettingRow {
                        title: qsTr("Ignore certificate errors")
                        description: qsTr("Bypass TLS certificate verification by default")
                        showDivider: false

                        ToggleSwitch {
                            id: vncIgnoreCertTile
                            warnWhenChecked: true
                            accessibleLabel: qsTr("Ignore certificate errors")
                            onToggled: checked = !checked
                        }
                    }
                }

                // Tab 4: Web
                ColumnLayout {
                    visible: dlg.activeTab === 4
                    Layout.fillWidth: true
                    spacing: 0

                    SettingRow {
                        title: qsTr("Use HTTPS")
                        description: qsTr("Default new web consoles to https://")

                        ToggleSwitch {
                            id: webUseTlsTile
                            accessibleLabel: qsTr("Use HTTPS")
                            onToggled: checked = !checked
                        }
                    }

                    SettingRow {
                        title: qsTr("Ignore certificate errors")
                        description: qsTr("Launch in an isolated profile accepting self-signed certs")
                        showDivider: false

                        ToggleSwitch {
                            id: webIgnoreCertTile
                            warnWhenChecked: true
                            accessibleLabel: qsTr("Ignore certificate errors")
                            onToggled: checked = !checked
                        }
                    }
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
                Layout.leftMargin: 16
                Layout.rightMargin: 20
                Layout.topMargin: 11
                Layout.bottomMargin: 12
                spacing: 8

                Button {
                    id: resetBtn
                    objectName: "settingsResetButton"
                    text: qsTr("Reset defaults")
                    flat: true
                    implicitHeight: 34
                    topInset: 0
                    bottomInset: 0
                    verticalPadding: 0
                    leftPadding: 10
                    rightPadding: 10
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
                            font.pixelSize: theme.fontPx(12)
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
                    implicitHeight: 34
                    topInset: 0
                    bottomInset: 0
                    verticalPadding: 0
                    leftPadding: 14
                    rightPadding: 14
                    Material.roundedScale: theme.radius
                    onClicked: dlg.close()
                    contentItem: Label {
                        text: cancelBtn.text
                        font.pixelSize: theme.fontPx(12)
                        color: theme.foreground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }

                Button {
                    id: saveBtn
                    objectName: "settingsSaveButton"
                    text: qsTr("Save")
                    implicitHeight: 34
                    topInset: 0
                    bottomInset: 0
                    verticalPadding: 0
                    leftPadding: 16
                    rightPadding: 16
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
