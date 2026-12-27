import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "connectionDialog"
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

    property bool editing: false
    property string editId: ""
    property bool hadKeyringPassword: false
    property bool clearPasswordChecked: false
    property bool showPassword: false
    property string currentProtocol: "ssh"
    property string selectedCredMode: "inherit"
    property string selectedCredId: ""
    property string selectedGroup: ""
    property string selectedDeviceType: ""
    property bool creatingFolder: false
    property bool favoriteChecked: false

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color dividerColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)
    readonly property color borderColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.18 : 0.22)
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.65 : 0.62)
    readonly property color cardBg: theme.colors.lighter_background || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.035 : 0.045)
    readonly property color subtleBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.05 : 0.06)
    readonly property color warnColor: theme.colors.yellow || "#e5a00d"

    readonly property string livePreviewText: {
        const h = hostField.text.trim()
        if (h === "")
            return currentProtocol.toUpperCase()
        const p = portField.text.trim()
        const u = (selectedCredMode === "custom" && currentProtocol !== "vnc" && currentProtocol !== "web")
            ? userField.text.trim()
            : ""
        const hostPart = p !== "" ? (h + ":" + p) : h
        return u !== "" ? (u + "@" + hostPart) : hostPart
    }

    component SectionCard: Rectangle {
        id: card
        property string sectionIcon: ""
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

                IconGlyph {
                    visible: card.sectionIcon !== ""
                    name: card.sectionIcon
                    size: 13
                    color: theme.accent
                    Layout.alignment: Qt.AlignVCenter
                }

                Label {
                    text: card.sectionTitle
                    font.pixelSize: theme.fontPx(10)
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
                font.pixelSize: theme.fontPx(12)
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

    function applyProtocolDefaults(proto) {
        const d = backend.connectionDefaults
        if (proto === "rdp") {
            portField.text = String(d.rdpPort || 3389)
            selectedCredMode = d.rdpCredentialMode || "inherit"
            fullscreenCheck.checked = !!d.rdpFullscreen
            dynamicResCheck.checked = d.rdpDynamicRes !== false
            audioCheck.checked = !!d.rdpAudio
            ignoreCertCheck.checked = !!d.rdpIgnoreCert
        } else if (proto === "ssh") {
            portField.text = String(d.sshPort || 22)
            selectedCredMode = d.sshCredentialMode || "inherit"
            extraArgsField.text = d.sshExtraArgs || ""
        } else if (proto === "vnc") {
            portField.text = String(d.vncPort || 5900)
            selectedCredMode = d.vncCredentialMode || "inherit"
            ignoreCertCheck.checked = !!d.vncIgnoreCert
        } else {
            useTlsCheck.checked = d.webUseTls !== false
            ignoreCertCheck.checked = !!d.webIgnoreCert
            portField.text = String(useTlsCheck.checked ? 443 : 80)
        }
    }

    function setProtocol(nextProto) {
        if (currentProtocol === nextProto)
            return
        const prevDefault = String(backend.defaultPortFor(currentProtocol, useTlsCheck.checked))
        currentProtocol = nextProto
        if (!editing) {
            applyProtocolDefaults(nextProto)
            syncCredBox()
            return
        }
        const trimmedPort = portField.text.trim()
        if (trimmedPort === "" || trimmedPort === prevDefault)
            portField.text = String(backend.defaultPortFor(nextProto, useTlsCheck.checked))
    }

    function syncCredBox() {
        let idx = 0
        for (let i = 0; i < backend.allCredentials.length; ++i) {
            if (backend.allCredentials[i].id === selectedCredId) {
                idx = i
                break
            }
        }
        linkedCredBox.currentIndex = backend.allCredentials.length > 0 ? idx : -1
        if (selectedCredId === "" && backend.allCredentials.length > 0)
            selectedCredId = backend.allCredentials[0].id
    }

    function syncGroupBox() {
        const items = [{ path: "", label: qsTr("Ungrouped") }]
        for (let i = 0; i < backend.groups.length; ++i) {
            const g = backend.groups[i]
            const indent = "   ".repeat(g.depth)
            const branch = g.depth > 0 ? "└ " : ""
            items.push({ path: g.path, label: indent + branch + g.label })
        }
        groupBox.model = items
        let idx = 0
        for (let i = 0; i < items.length; ++i) {
            if (items[i].path === selectedGroup) {
                idx = i
                break
            }
        }
        groupBox.currentIndex = idx
    }

    Connections {
        target: backend
        function onConnectionsChanged() {
            if (dlg.opened)
                dlg.syncGroupBox()
        }
    }

    function openNew(defaultGroup) {
        editing = false
        editId = ""
        hadKeyringPassword = false
        clearPasswordChecked = false
        showPassword = false
        creatingFolder = false
        newFolderField.text = ""
        nameField.text = ""
        const d = backend.connectionDefaults
        currentProtocol = d.defaultProtocol || "ssh"
        selectedGroup = (defaultGroup && !defaultGroup.startsWith("__")) ? defaultGroup : ""
        selectedDeviceType = ""
        hostField.text = ""
        selectedCredId = backend.allCredentials.length > 0 ? backend.allCredentials[0].id : ""
        userField.text = ""
        domainField.text = ""
        keyField.text = ""
        extraArgsField.text = d.sshExtraArgs || ""
        passwordField.text = ""
        useTlsCheck.checked = d.webUseTls !== false
        ignoreCertCheck.checked = false
        dynamicResCheck.checked = d.rdpDynamicRes !== false
        audioCheck.checked = !!d.rdpAudio
        fullscreenCheck.checked = !!d.rdpFullscreen
        applyProtocolDefaults(currentProtocol)
        favoriteChecked = false
        notesField.text = ""
        syncGroupBox()
        syncCredBox()
        open()
    }

    function openEdit(conn) {
        editing = true
        editId = conn.id || ""
        hadKeyringPassword = !!conn.hasKeyringPassword
        clearPasswordChecked = false
        showPassword = false
        creatingFolder = false
        newFolderField.text = ""
        nameField.text = conn.name || ""
        const protos = ["ssh", "rdp", "vnc", "web"]
        currentProtocol = protos.indexOf(conn.protocol || "ssh") >= 0 ? conn.protocol : "ssh"
        selectedGroup = conn.group || ""
        selectedDeviceType = conn.deviceType || ""
        hostField.text = conn.host || ""
        portField.text = String(conn.port || backend.defaultPortFor(currentProtocol, conn.useTls !== false))

        const modes = ["inherit", "linked", "custom", "none"]
        selectedCredMode = modes.indexOf(conn.credentialMode || "inherit") >= 0 ? conn.credentialMode : "inherit"
        selectedCredId = conn.credentialId || ""
        userField.text = conn.username || ""
        domainField.text = conn.domain || ""
        keyField.text = conn.keyFile || ""
        extraArgsField.text = conn.extraArgs || ""
        passwordField.text = ""
        useTlsCheck.checked = conn.useTls !== false
        ignoreCertCheck.checked = !!conn.ignoreCert
        dynamicResCheck.checked = conn.dynamicRes !== false
        audioCheck.checked = !!conn.audio
        fullscreenCheck.checked = !!conn.fullscreen
        favoriteChecked = !!conn.favorite
        notesField.text = conn.notes || ""
        syncGroupBox()
        syncCredBox()
        open()
    }

    function createFolderInline() {
        const clean = newFolderField.text.trim()
        if (clean === "") {
            newFolderField.forceActiveFocus()
            return
        }
        const created = backend.createGroup(selectedGroup, clean)
        if (created !== "") {
            selectedGroup = created
            newFolderField.text = ""
            creatingFolder = false
            syncGroupBox()
        }
    }

    function submit() {
        const host = hostField.text.trim()
        if (host === "") {
            hostField.forceActiveFocus()
            return
        }
        const parsedPort = parseInt(portField.text.trim(), 10)
        const webProto = currentProtocol === "web"
        const effMode = webProto ? "none" : selectedCredMode
        const payload = {
            name: nameField.text.trim() || host,
            protocol: currentProtocol,
            deviceType: selectedDeviceType,
            group: selectedGroup,
            host: host,
            port: isNaN(parsedPort) ? backend.defaultPortFor(currentProtocol, useTlsCheck.checked) : parsedPort,
            credentialMode: effMode,
            credentialId: effMode === "linked" ? selectedCredId : "",
            username: (effMode === "custom" && currentProtocol !== "vnc") ? userField.text.trim() : "",
            domain: (effMode === "custom" && currentProtocol === "rdp") ? domainField.text.trim() : "",
            keyFile: (effMode === "custom" && currentProtocol === "ssh") ? keyField.text.trim() : "",
            extraArgs: extraArgsField.text.trim(),
            useTls: useTlsCheck.checked,
            ignoreCert: ignoreCertCheck.checked,
            dynamicRes: dynamicResCheck.checked,
            audio: audioCheck.checked,
            fullscreen: fullscreenCheck.checked,
            favorite: favoriteChecked,
            notes: notesField.text
        }
        const removePwd = clearPasswordChecked || (editing && hadKeyringPassword && effMode !== "custom")
        if (editing)
            backend.updateConnection(editId, payload, webProto ? "" : passwordField.text, removePwd)
        else
            backend.addConnection(payload, webProto ? "" : passwordField.text)
        passwordField.text = ""
        close()
    }

    onOpened: nameField.forceActiveFocus()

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

                ProtocolBadge {
                    protocol: dlg.currentProtocol
                    Layout.alignment: Qt.AlignVCenter
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Label {
                        Layout.fillWidth: true
                        text: dlg.editing ? qsTr("Edit host") : qsTr("New host")
                        font.pixelSize: theme.fontPx(15)
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    Label {
                        Layout.fillWidth: true
                        text: dlg.livePreviewText
                        font.family: theme.monoFont
                        font.pixelSize: theme.fontPx(11)
                        color: dlg.mutedColor
                        elide: Text.ElideRight
                    }
                }

                Button {
                    id: favBtn
                    flat: true
                    implicitWidth: 32
                    implicitHeight: 32
                    topInset: 0
                    bottomInset: 0
                    padding: 0
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    Accessible.name: qsTr("Favorite")
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Favorite")
                    onClicked: dlg.favoriteChecked = !dlg.favoriteChecked
                    background: Rectangle {
                        radius: Math.min(6, theme.radius)
                        color: dlg.favoriteChecked
                            ? Qt.rgba(dlg.warnColor.r, dlg.warnColor.g, dlg.warnColor.b, 0.16)
                            : (favBtn.hovered ? dlg.subtleBg : "transparent")
                        border.width: dlg.favoriteChecked ? 1 : 0
                        border.color: Qt.rgba(dlg.warnColor.r, dlg.warnColor.g, dlg.warnColor.b, 0.45)
                    }
                    contentItem: Item {
                        IconGlyph {
                            anchors.centerIn: parent
                            name: dlg.favoriteChecked ? "star-filled" : "star"
                            size: 15
                            color: dlg.favoriteChecked ? dlg.warnColor : dlg.mutedColor
                        }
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
        id: connFlick
        readonly property bool overflowed: contentHeight > height + 1
        readonly property real maxViewport: Overlay.overlay ? Math.max(120, Overlay.overlay.height - 210) : 480
        implicitWidth: 590
        implicitHeight: Math.min(maxViewport, contentHeight)
        contentHeight: formLayout.implicitHeight + 24
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {
            id: connScrollBar
            policy: ScrollBar.AsNeeded
        }

        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: formLayout
            x: 18
            y: 12
            width: connFlick.width - 36 - (connFlick.overflowed ? 12 : 0)
            spacing: 12

            // Section 1: Endpoint & folder hierarchy.
            SectionCard {
                sectionIcon: "server"
                sectionTitle: qsTr("CONNECTION")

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
                            id: protoPill
                            required property var modelData
                            readonly property bool active: dlg.currentProtocol === modelData.value
                            readonly property color protoColor: {
                                switch (modelData.value) {
                                case "ssh": return theme.colors.green || theme.accent
                                case "rdp": return theme.colors.blue || theme.accent
                                case "vnc": return theme.colors.magenta || theme.accent
                                default: return theme.colors.cyan || theme.accent
                                }
                            }
                            implicitWidth: pillLbl.implicitWidth + 18
                            implicitHeight: 24
                            radius: Math.min(4, theme.radius)
                            color: active
                                ? Qt.rgba(protoColor.r, protoColor.g, protoColor.b, 0.20)
                                : (pillMouse.containsMouse ? dlg.subtleBg : "transparent")
                            border.width: 1
                            border.color: active
                                ? Qt.rgba(protoColor.r, protoColor.g, protoColor.b, 0.65)
                                : dlg.borderColor

                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.text
                            Accessible.checked: active

                            Label {
                                id: pillLbl
                                anchors.centerIn: parent
                                text: protoPill.modelData.text
                                font.pixelSize: theme.fontPx(10)
                                font.bold: true
                                color: protoPill.active ? protoPill.protoColor : dlg.mutedColor
                            }
                            MouseArea {
                                id: pillMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: dlg.setProtocol(protoPill.modelData.value)
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    IconGlyph {
                        name: "edit"
                        size: 14
                        color: dlg.mutedColor
                        Layout.alignment: Qt.AlignVCenter
                    }

                    TextField {
                        id: nameField
                        objectName: "dialogNameField"
                        Layout.fillWidth: true
                        placeholderText: qsTr("Name")
                        onAccepted: dlg.submit()
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    IconGlyph {
                        name: "server"
                        size: 14
                        color: dlg.mutedColor
                        Layout.alignment: Qt.AlignVCenter
                    }

                    TextField {
                        id: hostField
                        objectName: "dialogHostField"
                        Layout.fillWidth: true
                        font.family: theme.monoFont
                        placeholderText: dlg.currentProtocol === "web" ? qsTr("Host or URL") : qsTr("Host or IP")
                        onAccepted: dlg.submit()
                    }

                    TextField {
                        id: portField
                        objectName: "dialogPortField"
                        Layout.preferredWidth: 96
                        font.family: theme.monoFont
                        placeholderText: qsTr("Port")
                        inputMethodHints: Qt.ImhDigitsOnly
                        onAccepted: dlg.submit()
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    IconGlyph {
                        name: "folder"
                        size: 14
                        color: dlg.selectedGroup !== "" ? theme.accent : dlg.mutedColor
                        Layout.alignment: Qt.AlignVCenter
                    }

                    ComboBox {
                        id: groupBox
                        objectName: "dialogGroupBox"
                        Layout.fillWidth: true
                        Material.roundedScale: theme.radius
                        textRole: "label"
                        valueRole: "path"
                        onActivated: dlg.selectedGroup = currentValue
                    }

                    Button {
                        id: newFolderInlineBtn
                        objectName: "dialogNewFolderButton"
                        flat: true
                        Layout.alignment: Qt.AlignVCenter
                        implicitWidth: 36
                        implicitHeight: 36
                        topInset: 0
                        bottomInset: 0
                        padding: 0
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        Accessible.name: qsTr("New folder")
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("New folder")
                        onClicked: {
                            dlg.creatingFolder = !dlg.creatingFolder
                            if (dlg.creatingFolder)
                                newFolderField.forceActiveFocus()
                        }
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: dlg.creatingFolder
                                ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)
                                : (newFolderInlineBtn.hovered ? dlg.subtleBg : "transparent")
                            border.width: 1
                            border.color: dlg.creatingFolder ? theme.accent : dlg.borderColor
                        }
                        contentItem: Item {
                            IconGlyph { anchors.centerIn: parent; name: "folder-plus"; size: 14; color: theme.accent }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    visible: dlg.creatingFolder

                    TextField {
                        id: newFolderField
                        objectName: "dialogNewFolderField"
                        Layout.fillWidth: true
                        placeholderText: dlg.selectedGroup !== ""
                            ? qsTr("Subfolder under \"%1\"").arg(dlg.selectedGroup)
                            : qsTr("New top-level folder")
                        onAccepted: dlg.createFolderInline()
                    }

                    Button {
                        id: addFolderBtn
                        text: qsTr("Add")
                        implicitHeight: 34
                        topInset: 0
                        bottomInset: 0
                        verticalPadding: 0
                        leftPadding: 14
                        rightPadding: 14
                        Material.roundedScale: theme.radius
                        onClicked: dlg.createFolderInline()
                        background: Rectangle {
                            color: theme.accent
                            radius: Math.min(6, theme.radius)
                            opacity: addFolderBtn.down ? 0.84 : (addFolderBtn.hovered ? 0.92 : 1.0)
                        }
                        contentItem: Label {
                            text: addFolderBtn.text
                            font.pixelSize: theme.fontPx(12)
                            font.bold: true
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    IconGlyph {
                        name: {
                            switch (dlg.selectedDeviceType) {
                            case "server": return "server"
                            case "pc": return "monitor"
                            case "network": return "network"
                            case "hypervisor": return "cpu"
                            case "storage": return "hard-drive"
                            case "printer": return "printer"
                            default: return "grid"
                            }
                        }
                        size: 14
                        color: dlg.mutedColor
                        Layout.alignment: Qt.AlignVCenter
                    }

                    ComboBox {
                        id: deviceTypeBox
                        objectName: "dialogDeviceTypeBox"
                        Layout.fillWidth: true
                        Material.roundedScale: theme.radius
                        textRole: "label"
                        valueRole: "value"
                        model: [
                            { value: "", label: qsTr("Device type: Auto (safe detect)") },
                            { value: "server", label: qsTr("Server") },
                            { value: "pc", label: qsTr("PC / Workstation") },
                            { value: "network", label: qsTr("Network") },
                            { value: "hypervisor", label: qsTr("Hypervisor") },
                            { value: "storage", label: qsTr("Storage / NAS") },
                            { value: "printer", label: qsTr("Printer") }
                        ]
                        currentIndex: {
                            const m = model
                            for (let i = 0; i < m.length; ++i) {
                                if (m[i].value === dlg.selectedDeviceType)
                                    return i
                            }
                            return 0
                        }
                        onActivated: dlg.selectedDeviceType = currentValue
                    }
                }
            }

            // Section 2: Centralized credential binding (excluded for browser-opened Web consoles).
            SectionCard {
                objectName: "connectionCredBox"
                visible: dlg.currentProtocol !== "web"
                sectionIcon: "key"
                sectionTitle: qsTr("CREDENTIAL")

                headerRight: ComboBox {
                    id: credModeBox
                    Layout.preferredWidth: 230
                    Layout.preferredHeight: 32
                    font.pixelSize: theme.fontPx(12)
                    Material.roundedScale: theme.radius
                    textRole: "text"
                    valueRole: "value"
                    currentIndex: Math.max(0, ["inherit", "linked", "custom", "none"].indexOf(dlg.selectedCredMode))
                    model: [
                        { text: qsTr("Inherit (group / workspace)"), value: "inherit" },
                        { text: qsTr("Linked credential"), value: "linked" },
                        { text: qsTr("Custom override"), value: "custom" },
                        { text: qsTr("Prompt on connect"), value: "none" }
                    ]
                    onActivated: {
                        dlg.selectedCredMode = currentValue
                        dlg.syncCredBox()
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    visible: dlg.selectedCredMode === "inherit"

                    IconGlyph {
                        name: "link"
                        size: 13
                        color: dlg.mutedColor
                        Layout.alignment: Qt.AlignVCenter
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: theme.fontPx(11)
                        color: dlg.mutedColor
                        text: qsTr("Resolves from parent folder or workspace default")
                    }
                }

                ComboBox {
                    id: linkedCredBox
                    Layout.fillWidth: true
                    visible: dlg.selectedCredMode === "linked" && backend.allCredentials.length > 0
                    Material.roundedScale: theme.radius
                    textRole: "label"
                    valueRole: "id"
                    model: {
                        const items = []
                        for (let i = 0; i < backend.allCredentials.length; ++i) {
                            const c = backend.allCredentials[i]
                            items.push({ id: c.id, label: c.name + "  —  " + c.summary })
                        }
                        return items
                    }
                    onActivated: dlg.selectedCredId = currentValue
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    visible: dlg.selectedCredMode === "linked" && backend.allCredentials.length === 0

                    IconGlyph { name: "alert"; size: 13; color: dlg.warnColor; Layout.alignment: Qt.AlignVCenter }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: theme.fontPx(11)
                        color: dlg.warnColor
                        text: qsTr("No credentials in this workspace yet. Add one in the Credentials view.")
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: dlg.selectedCredMode === "custom" && dlg.currentProtocol !== "vnc"
                    spacing: 10

                    IconGlyph {
                        name: "user"
                        size: 14
                        color: dlg.mutedColor
                        Layout.alignment: Qt.AlignVCenter
                    }

                    TextField {
                        id: userField
                        objectName: "connectionUserField"
                        Layout.fillWidth: true
                        placeholderText: qsTr("Username")
                        onAccepted: dlg.submit()
                    }

                    TextField {
                        id: domainField
                        Layout.fillWidth: true
                        visible: dlg.currentProtocol === "rdp"
                        placeholderText: qsTr("Domain (optional)")
                        onAccepted: dlg.submit()
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: dlg.selectedCredMode === "custom" && dlg.currentProtocol === "ssh"
                    spacing: 10

                    IconGlyph {
                        name: "file"
                        size: 14
                        color: dlg.mutedColor
                        Layout.alignment: Qt.AlignVCenter
                    }

                    TextField {
                        id: keyField
                        Layout.fillWidth: true
                        font.family: theme.monoFont
                        placeholderText: qsTr("SSH identity file (optional)")
                        onAccepted: dlg.submit()
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: dlg.selectedCredMode === "custom" && (dlg.currentProtocol === "rdp" || dlg.currentProtocol === "vnc")
                    spacing: 8

                    IconGlyph {
                        name: "lock"
                        size: 14
                        color: dlg.mutedColor
                        Layout.alignment: Qt.AlignVCenter
                    }

                    TextField {
                        id: passwordField
                        objectName: "connectionPasswordField"
                        Layout.fillWidth: true
                        echoMode: dlg.showPassword ? TextInput.Normal : TextInput.Password
                        placeholderText: dlg.hadKeyringPassword
                            ? qsTr("Replace keyring password (leave blank to keep)")
                            : qsTr("Password (stored in system keyring)")
                        onAccepted: dlg.submit()
                    }

                    Button {
                        id: togglePwdBtn
                        implicitWidth: 36
                        implicitHeight: 36
                        topInset: 0
                        bottomInset: 0
                        padding: 0
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        Accessible.name: dlg.showPassword ? qsTr("Hide password") : qsTr("Show password")
                        ToolTip.visible: hovered
                        ToolTip.text: dlg.showPassword ? qsTr("Hide password") : qsTr("Show password")
                        onClicked: dlg.showPassword = !dlg.showPassword
                        contentItem: Item {
                            IconGlyph {
                                anchors.centerIn: parent
                                name: dlg.showPassword ? "eye-off" : "eye"
                                size: 15
                                color: dlg.mutedColor
                            }
                        }
                    }
                }

                CheckBox {
                    visible: dlg.selectedCredMode === "custom" && (dlg.currentProtocol === "rdp" || dlg.currentProtocol === "vnc") && dlg.hadKeyringPassword
                    text: qsTr("Remove saved keyring password")
                    padding: 0
                    checked: dlg.clearPasswordChecked
                    onToggled: dlg.clearPasswordChecked = checked
                }
            }

            // Section 3: Protocol-specific options in ordered tiles.
            SectionCard {
                sectionIcon: "activity"
                sectionTitle: qsTr("OPTIONS")

                RowLayout {
                    Layout.fillWidth: true
                    visible: dlg.currentProtocol === "ssh"
                    spacing: 10

                    IconGlyph {
                        name: "edit"
                        size: 14
                        color: dlg.mutedColor
                        Layout.alignment: Qt.AlignVCenter
                    }

                    TextField {
                        id: extraArgsField
                        Layout.fillWidth: true
                        font.family: theme.monoFont
                        placeholderText: qsTr("Extra SSH args (e.g. -J bastion)")
                        onAccepted: dlg.submit()
                    }
                }

                GridLayout {
                    Layout.fillWidth: true
                    visible: dlg.currentProtocol !== "ssh"
                    columns: 2
                    columnSpacing: 8
                    rowSpacing: 8

                    OptionTile {
                        id: fullscreenCheck
                        visible: dlg.currentProtocol === "rdp"
                        iconName: "layers"
                        labelText: qsTr("Fullscreen")
                        onToggled: checked = !checked
                    }

                    OptionTile {
                        id: dynamicResCheck
                        visible: dlg.currentProtocol === "rdp"
                        iconName: "refresh"
                        labelText: qsTr("Dynamic resolution")
                        onToggled: checked = !checked
                    }

                    OptionTile {
                        id: audioCheck
                        visible: dlg.currentProtocol === "rdp"
                        iconName: "activity"
                        labelText: qsTr("Audio")
                        onToggled: checked = !checked
                    }

                    OptionTile {
                        id: useTlsCheck
                        visible: dlg.currentProtocol === "web"
                        iconName: "lock"
                        labelText: qsTr("Use HTTPS")
                        onToggled: {
                            checked = !checked
                            if (!dlg.editing)
                                portField.text = String(backend.defaultPortFor(dlg.currentProtocol, checked))
                        }
                    }

                    OptionTile {
                        id: ignoreCertCheck
                        visible: dlg.currentProtocol === "rdp" || dlg.currentProtocol === "web" || dlg.currentProtocol === "vnc"
                        iconName: "alert"
                        labelText: qsTr("Ignore certificate errors")
                        warnWhenChecked: true
                        onToggled: checked = !checked
                    }
                }
            }

            // Section 4: Notes.
            SectionCard {
                sectionIcon: "file"
                sectionTitle: qsTr("NOTES")

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: Math.max(76, notesField.implicitHeight + 16)
                    radius: Math.min(6, theme.radius)
                    color: Qt.rgba(theme.background.r, theme.background.g, theme.background.b, 0.55)
                    border.width: 1
                    border.color: notesField.activeFocus ? theme.accent : dlg.borderColor

                    TextArea {
                        id: notesField
                        anchors.fill: parent
                        anchors.margins: 6
                        topPadding: 6
                        bottomPadding: 6
                        leftPadding: 6
                        rightPadding: 6
                        background: null
                        placeholderText: qsTr("Notes")
                        wrapMode: TextEdit.Wrap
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

                Item { Layout.fillWidth: true }

                Button {
                    id: connCancelBtn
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
                        text: connCancelBtn.text
                        font.pixelSize: theme.fontPx(12)
                        color: theme.foreground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }

                Button {
                    id: saveBtn
                    objectName: "dialogSaveButton"
                    text: dlg.editing ? qsTr("Save") : qsTr("Add")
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
                        opacity: !saveBtn.enabled ? 0.45 : (saveBtn.down ? 0.84 : (saveBtn.hovered ? 0.92 : 1.0))
                    }
                    contentItem: RowLayout {
                        spacing: 6
                        IconGlyph {
                            name: "check"
                            size: 13
                            color: theme.accentForeground
                            Layout.alignment: Qt.AlignVCenter
                        }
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
