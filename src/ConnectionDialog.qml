import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "connectionDialog"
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
    property string saveError: ""

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color dividerColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, Qt.platform.os === "windows" ? (theme.light ? 0.07 : 0.08) : 0.12)
    readonly property color borderColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, Qt.platform.os === "windows" ? 0.10 : (theme.light ? 0.18 : 0.22))
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.65 : 0.60)
    readonly property color sidebarBg: theme.colors.lighter_background || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.03 : 0.04)
    readonly property color subtleBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.05 : 0.07)
    readonly property color fieldBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.03 : 0.055)
    readonly property color warnColor: theme.colors.yellow || "#e5a00d"

    readonly property string effectiveGroupDeviceType: {
        const g = dlg.selectedGroup || ""
        if (g === "")
            return ""
        for (let i = 0; i < backend.groups.length; ++i) {
            if (backend.groups[i].path === g)
                return backend.groups[i].effectiveDeviceType || ""
        }
        return ""
    }

    readonly property string livePreviewText: {
        const h = hostField.text.trim()
        if (h === "")
            return currentProtocol.toUpperCase()
        if (currentProtocol === "web") {
            if (/^https?:\/\//i.test(h))
                return h
            return (useTlsCheck.checked ? "https://" : "http://") + h
        }
        const p = portField.text.trim()
        const u = (selectedCredMode === "custom" && currentProtocol !== "vnc")
            ? userField.text.trim()
            : ""
        const hostPart = p !== "" ? (h + ":" + p) : h
        return u !== "" ? (u + "@" + hostPart) : hostPart
    }

    readonly property var tabMeta: [
        { title: qsTr("General"), subtitle: qsTr("Protocol, endpoint, folder, and device type"), icon: "server" },
        { title: qsTr("Credential"), subtitle: qsTr("Authentication and OS keyring secret"), icon: "key" },
        { title: qsTr("Options"), subtitle: qsTr("Protocol-specific connection behavior"), icon: "activity" },
        { title: qsTr("Notes"), subtitle: qsTr("Optional documentation for this host"), icon: "file" }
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

    Shortcut { sequence: "Ctrl+1"; enabled: dlg.opened; onActivated: dlg.activeTab = 0 }
    Shortcut { sequence: "Ctrl+2"; enabled: dlg.opened && dlg.currentProtocol !== "web"; onActivated: dlg.activeTab = 1 }
    Shortcut { sequence: "Ctrl+3"; enabled: dlg.opened; onActivated: dlg.activeTab = 2 }
    Shortcut { sequence: "Ctrl+4"; enabled: dlg.opened; onActivated: dlg.activeTab = 3 }
    Shortcut { sequence: "Ctrl+S"; enabled: dlg.opened; onActivated: dlg.submit() }

    onCurrentProtocolChanged: {
        if (currentProtocol === "web" && activeTab === 1)
            activeTab = 0
    }

    component CategoryButton: Rectangle {
        id: cat
        property int tabIndex: 0
        property string labelText: ""
        property string iconName: ""
        property int shortcutNum: 0
        readonly property bool active: dlg.activeTab === tabIndex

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
            color: theme.accent
            anchors.left: parent.left
            anchors.leftMargin: 3
            anchors.verticalCenter: parent.verticalCenter
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 10
            spacing: 10

            IconGlyph {
                visible: cat.iconName !== ""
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
                visible: cat.shortcutNum > 0 && (catMouse.containsMouse || cat.active)
                text: "^" + cat.shortcutNum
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
            onClicked: dlg.activeTab = cat.tabIndex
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
            Layout.topMargin: 10
            Layout.bottomMargin: 10
            spacing: 16

            ColumnLayout {
                Layout.fillWidth: false
                Layout.preferredWidth: 136
                Layout.minimumWidth: 136
                Layout.maximumWidth: 136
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
                Layout.fillWidth: true
                Layout.minimumWidth: 180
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

    component ToggleRow: ColumnLayout {
        id: trow
        property string title: ""
        property string description: ""
        property bool showDivider: true
        default property alias controlData: tcontrolSlot.data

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
                    text: trow.title
                    font.pixelSize: theme.fontPx(12)
                    font.weight: Font.Medium
                    color: theme.foreground
                    wrapMode: Text.WordWrap
                }

                Label {
                    Layout.fillWidth: true
                    visible: trow.description !== ""
                    text: trow.description
                    font.pixelSize: theme.fontPx(11)
                    color: dlg.mutedColor
                    wrapMode: Text.WordWrap
                }
            }

            RowLayout {
                id: tcontrolSlot
                spacing: 6
                Layout.alignment: Qt.AlignVCenter
            }
        }

        Rectangle {
            visible: trow.showDivider
            Layout.fillWidth: true
            implicitHeight: 1
            color: dlg.dividerColor
        }
    }

    component ToggleSwitch: Item {
        id: sw
        property bool checked: false
        property bool warnWhenChecked: false
        property string accessibleLabel: ""
        signal toggled()

        readonly property color activeTint: warnWhenChecked ? dlg.warnColor : theme.accent

        implicitWidth: 40
        implicitHeight: 22
        activeFocusOnTab: true
        Accessible.role: Accessible.CheckBox
        Accessible.name: accessibleLabel
        Accessible.checked: checked

        Keys.onSpacePressed: function(ev) { ev.accepted = true; toggled() }
        Keys.onReturnPressed: function(ev) { ev.accepted = true; toggled() }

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
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                sw.forceActiveFocus()
                sw.toggled()
            }
        }
    }

    component InlineInput: Rectangle {
        id: box
        property alias text: input.text
        property alias echoMode: input.echoMode
        property alias inputObjectName: input.objectName
        property string placeholder: ""
        property bool digitsOnly: false
        property bool mono: false
        property string accessibleLabel: ""
        signal accepted()

        Layout.fillWidth: !digitsOnly
        Layout.minimumWidth: digitsOnly ? 78 : 120
        implicitWidth: digitsOnly ? 78 : 220
        implicitHeight: 34
        radius: Math.min(6, theme.radius)
        color: dlg.fieldBg
        border.width: input.activeFocus ? 1.5 : 1
        border.color: input.activeFocus ? theme.accent : dlg.borderColor

        function forceInputFocus() {
            input.forceActiveFocus()
        }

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
                    bottom: 1
                    top: 65535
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
            ignoreCertCheck.checked = false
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
        if (nextProto !== "rdp" && nextProto !== "vnc")
            passwordField.text = ""
        if (nextProto === "ssh")
            ignoreCertCheck.checked = false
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
        credModeBox.currentIndex = Math.max(0, ["inherit", "linked", "custom", "none"].indexOf(selectedCredMode))
        let idx = -1
        for (let i = 0; i < backend.allCredentials.length; ++i) {
            if (backend.allCredentials[i].id === selectedCredId) {
                idx = i
                break
            }
        }
        if (selectedCredId === "" && backend.allCredentials.length > 0) {
            idx = 0
            selectedCredId = backend.allCredentials[0].id
        }
        linkedCredBox.currentIndex = idx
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
        activeTab = 0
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
        deviceTypeBox.syncIndex()
        open()
    }

    function openEdit(conn) {
        activeTab = 0
        editing = true
        editId = conn.id || ""
        hadKeyringPassword = !!conn.hasKeyringPassword
        clearPasswordChecked = false
        showPassword = false
        creatingFolder = false
        newFolderField.text = ""
        nameField.text = conn.name || ""
        const protos = ["ssh", "rdp", "vnc", "web"]
        const rawProto = conn.protocol || "ssh"
        currentProtocol = protos.indexOf(rawProto) >= 0 ? rawProto : "ssh"
        selectedGroup = conn.group || ""
        selectedDeviceType = conn.deviceType || ""
        const rawHost = conn.host || ""
        const rawPort = conn.port || backend.defaultPortFor(currentProtocol, conn.useTls !== false)
        const rawTls = conn.useTls !== false
        if (currentProtocol === "web" && rawHost !== "" && !/^https?:\/\//i.test(rawHost)) {
            const defPort = rawTls ? 443 : 80
            const hasExplicitPort = /:\d+(?:[/?#]|$)/.test(rawHost)
            const splitIdx = rawHost.search(/[/?#]/)
            const auth = splitIdx >= 0 ? rawHost.slice(0, splitIdx) : rawHost
            const suffix = splitIdx >= 0 ? rawHost.slice(splitIdx) : ""
            const portSuffix = (!hasExplicitPort && rawPort > 0 && rawPort !== defPort) ? (":" + rawPort) : ""
            hostField.text = (rawTls ? "https://" : "http://") + auth + portSuffix + suffix
        } else {
            hostField.text = rawHost
        }
        portField.text = String(rawPort)

        const modes = ["inherit", "linked", "custom", "none"]
        const rawMode = conn.credentialMode || "inherit"
        selectedCredMode = modes.indexOf(rawMode) >= 0 ? rawMode : "inherit"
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
        deviceTypeBox.syncIndex()
        open()
    }

    function createFolderInline() {
        const clean = newFolderField.text.trim()
        if (clean === "") {
            newFolderField.forceInputFocus()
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
            activeTab = 0
            hostField.forceInputFocus()
            return
        }
        const webProto = currentProtocol === "web"
        let effectiveTls = useTlsCheck.checked
        let parsedPort = parseInt(portField.text.trim(), 10)
        if (webProto) {
            const urlMatch = host.match(/^(https?):\/\/(?:\[[^\]]+\]|[^:/?#]+)(?::(\d+))?/i)
            if (urlMatch) {
                effectiveTls = urlMatch[1].toLowerCase() === "https"
                useTlsCheck.checked = effectiveTls
                if (urlMatch[2])
                    parsedPort = parseInt(urlMatch[2], 10)
                else
                    parsedPort = effectiveTls ? 443 : 80
            }
        }
        const effMode = webProto ? "none" : selectedCredMode
        const payload = {
            name: nameField.text.trim() || host,
            protocol: currentProtocol,
            deviceType: selectedDeviceType,
            group: selectedGroup,
            host: host,
            port: isNaN(parsedPort) ? backend.defaultPortFor(currentProtocol, effectiveTls) : parsedPort,
            credentialMode: effMode,
            credentialId: effMode === "linked" ? selectedCredId : "",
            username: (effMode === "custom" && currentProtocol !== "vnc") ? userField.text.trim() : "",
            domain: (effMode === "custom" && currentProtocol === "rdp") ? domainField.text.trim() : "",
            keyFile: (effMode === "custom" && currentProtocol === "ssh") ? keyField.text.trim() : "",
            extraArgs: currentProtocol === "ssh" ? extraArgsField.text.trim() : "",
            useTls: effectiveTls,
            ignoreCert: currentProtocol === "ssh" ? false : ignoreCertCheck.checked,
            dynamicRes: dynamicResCheck.checked,
            audio: audioCheck.checked,
            fullscreen: fullscreenCheck.checked,
            favorite: favoriteChecked,
            notes: notesField.text
        }
        const supportsPassword = (currentProtocol === "rdp" || currentProtocol === "vnc") && effMode === "custom"
        const submittedPassword = supportsPassword ? passwordField.text : ""
        const removePwd = clearPasswordChecked || (editing && hadKeyringPassword && !supportsPassword)
        const saved = editing
            ? backend.updateConnection(editId, payload, submittedPassword, removePwd)
            : backend.addConnection(payload, submittedPassword) !== ""
        if (!saved) {
            saveError = backend.statusMessage
            return
        }
        passwordField.text = ""
        close()
    }

    onOpened: {
        saveError = ""
        nameField.forceInputFocus()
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

                ProtocolBadge {
                    protocol: dlg.currentProtocol
                    Layout.alignment: Qt.AlignVCenter
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1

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
                    implicitWidth: 30
                    implicitHeight: 30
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
                            size: 14
                            color: dlg.favoriteChecked ? dlg.warnColor : dlg.mutedColor
                        }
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
        implicitWidth: Overlay.overlay ? Math.min(700, Math.max(540, Overlay.overlay.width - 48)) : 680
        implicitHeight: {
            const cap = Overlay.overlay ? Math.max(260, Overlay.overlay.height - 200) : 420
            return Math.min(cap, 412)
        }
        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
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

                    CategoryButton { tabIndex: 0; labelText: qsTr("General"); iconName: "server"; shortcutNum: 1 }
                    CategoryButton { visible: dlg.currentProtocol !== "web"; tabIndex: 1; labelText: qsTr("Credential"); iconName: "key"; shortcutNum: 2 }
                    CategoryButton { tabIndex: 2; labelText: qsTr("Options"); iconName: "activity"; shortcutNum: 3 }
                    CategoryButton { tabIndex: 3; labelText: qsTr("Notes"); iconName: "file"; shortcutNum: 4 }

                    Item { Layout.fillHeight: true }

                    Label {
                        Layout.fillWidth: true
                        Layout.leftMargin: 6
                        Layout.rightMargin: 6
                        Layout.bottomMargin: 2
                        text: "Ctrl+1–4 · Ctrl+S"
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

                        IconGlyph {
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
                            title: qsTr("Protocol")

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
                                        id: protoPill
                                        required property var modelData
                                        readonly property bool active: dlg.currentProtocol === modelData.value
                                        readonly property color tint: dlg.protoColor(modelData.value)
                                        implicitWidth: pillLbl.implicitWidth + 16
                                        implicitHeight: 28
                                        radius: Math.min(5, theme.radius)
                                        color: active
                                            ? Qt.rgba(tint.r, tint.g, tint.b, theme.light ? 0.16 : 0.22)
                                            : (pillMouse.containsMouse ? dlg.subtleBg : "transparent")
                                        border.width: 1
                                        border.color: active ? Qt.rgba(tint.r, tint.g, tint.b, 0.65) : dlg.borderColor

                                        Accessible.role: Accessible.RadioButton
                                        Accessible.name: modelData.text
                                        Accessible.checked: active

                                        Label {
                                            id: pillLbl
                                            anchors.centerIn: parent
                                            text: protoPill.modelData.text
                                            font.family: theme.monoFont
                                            font.pixelSize: theme.fontPx(10)
                                            font.bold: true
                                            color: protoPill.active ? protoPill.tint : dlg.mutedColor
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
                        }

                        SettingRow {
                            title: qsTr("Name")

                            InlineInput {
                                id: nameField
                                inputObjectName: "dialogNameField"
                                placeholder: qsTr("Name")
                                accessibleLabel: qsTr("Name")
                                onAccepted: dlg.submit()
                            }
                        }

                        SettingRow {
                            title: dlg.currentProtocol === "web" ? qsTr("URL") : qsTr("Host or IP")

                            InlineInput {
                                id: hostField
                                inputObjectName: "dialogHostField"
                                mono: true
                                placeholder: dlg.currentProtocol === "web" ? "https://host:8006/path" : qsTr("Host or IP")
                                accessibleLabel: dlg.currentProtocol === "web" ? qsTr("URL") : qsTr("Host or IP")
                                onAccepted: dlg.submit()
                            }

                            InlineInput {
                                id: portField
                                inputObjectName: "dialogPortField"
                                visible: dlg.currentProtocol !== "web"
                                Layout.fillWidth: false
                                Layout.preferredWidth: 82
                                mono: true
                                digitsOnly: true
                                placeholder: qsTr("Port")
                                accessibleLabel: qsTr("Port")
                                onAccepted: dlg.submit()
                            }
                        }

                        SettingRow {
                            title: qsTr("Folder")

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6

                                    ComboBox {
                                        id: groupBox
                                        objectName: "dialogGroupBox"
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 34
                                        font.pixelSize: theme.fontPx(12)
                                        Material.roundedScale: theme.radius
                                        textRole: "label"
                                        valueRole: "path"
                                        onActivated: dlg.selectedGroup = currentValue
                                    }

                                    Button {
                                        id: newFolderInlineBtn
                                        objectName: "dialogNewFolderButton"
                                        flat: true
                                        implicitWidth: 34
                                        implicitHeight: 34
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
                                                newFolderField.forceInputFocus()
                                        }
                                        background: Rectangle {
                                            radius: Math.min(6, theme.radius)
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
                                    visible: dlg.creatingFolder
                                    spacing: 6

                                    InlineInput {
                                        id: newFolderField
                                        inputObjectName: "dialogNewFolderField"
                                        placeholder: dlg.selectedGroup !== ""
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
                                        leftPadding: 12
                                        rightPadding: 12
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
                            }
                        }

                        SettingRow {
                            title: qsTr("Device type")
                            showDivider: false

                            DeviceTypePicker {
                                id: deviceTypeBox
                                objectName: "dialogDeviceTypeBox"
                                Layout.fillWidth: true
                                selectedType: dlg.selectedDeviceType
                                emptyIcon: dlg.effectiveGroupDeviceType !== ""
                                    ? deviceTypeBox.iconFor(dlg.effectiveGroupDeviceType)
                                    : "grid"
                                emptyLabel: dlg.effectiveGroupDeviceType !== ""
                                    ? qsTr("Auto (group: %1)").arg(deviceTypeBox.labelFor(dlg.effectiveGroupDeviceType))
                                    : qsTr("Device type: Auto")
                                mutedColor: dlg.mutedColor
                                borderColor: dlg.borderColor
                                onTypeSelected: function(deviceType) { dlg.selectedDeviceType = deviceType }
                            }
                        }
                    }

                    // Tab 1: Credential
                    ColumnLayout {
                        objectName: "connectionCredBox"
                        visible: dlg.activeTab === 1 && dlg.currentProtocol !== "web"
                        Layout.fillWidth: true
                        spacing: 0

                        SettingRow {
                            title: qsTr("Credential mode")
                            showDivider: dlg.selectedCredMode !== "none"

                            ComboBox {
                                id: credModeBox
                                Layout.fillWidth: true
                                Layout.preferredHeight: 34
                                font.pixelSize: theme.fontPx(12)
                                Material.roundedScale: theme.radius
                                textRole: "text"
                                valueRole: "value"
                                Component.onCompleted: currentIndex = Math.max(0, ["inherit", "linked", "custom", "none"].indexOf(dlg.selectedCredMode))
                                model: [
                                    { text: qsTr("Inherit (group / workspace)"), value: "inherit" },
                                    { text: qsTr("Linked credential"), value: "linked" },
                                    { text: qsTr("Custom override"), value: "custom" },
                                    { text: qsTr("Prompt on connect"), value: "none" }
                                ]
                                onModelChanged: currentIndex = Math.max(0, ["inherit", "linked", "custom", "none"].indexOf(dlg.selectedCredMode))
                                onActivated: {
                                    dlg.selectedCredMode = currentValue
                                    if (currentValue !== "custom")
                                        passwordField.text = ""
                                    dlg.syncCredBox()
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 12
                            spacing: 8
                            visible: dlg.selectedCredMode === "inherit"

                            IconGlyph { name: "link"; size: 13; color: dlg.mutedColor; Layout.alignment: Qt.AlignVCenter }
                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                font.pixelSize: theme.fontPx(11)
                                color: dlg.mutedColor
                                text: qsTr("Resolves from parent folder or workspace default")
                            }
                        }

                        SettingRow {
                            visible: dlg.selectedCredMode === "linked" && backend.allCredentials.length > 0
                            title: qsTr("Linked credential")
                            showDivider: false

                            ComboBox {
                                id: linkedCredBox
                                Layout.fillWidth: true
                                Layout.preferredHeight: 34
                                font.pixelSize: theme.fontPx(12)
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
                                onModelChanged: dlg.syncCredBox()
                                onActivated: dlg.selectedCredId = currentValue
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 12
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

                        SettingRow {
                            visible: dlg.selectedCredMode === "custom" && dlg.currentProtocol !== "vnc"
                            title: qsTr("Username")

                            InlineInput {
                                id: userField
                                inputObjectName: "connectionUserField"
                                placeholder: qsTr("Username")
                                accessibleLabel: qsTr("Username")
                                onAccepted: dlg.submit()
                            }
                        }

                        SettingRow {
                            visible: dlg.selectedCredMode === "custom" && dlg.currentProtocol === "rdp"
                            title: qsTr("Domain (optional)")

                            InlineInput {
                                id: domainField
                                placeholder: qsTr("Domain (optional)")
                                onAccepted: dlg.submit()
                            }
                        }

                        SettingRow {
                            visible: dlg.selectedCredMode === "custom" && dlg.currentProtocol === "ssh"
                            title: qsTr("SSH identity file")
                            showDivider: false

                            InlineInput {
                                id: keyField
                                mono: true
                                placeholder: qsTr("SSH identity file (optional)")
                                onAccepted: dlg.submit()
                            }
                        }

                        SettingRow {
                            visible: dlg.selectedCredMode === "custom" && (dlg.currentProtocol === "rdp" || dlg.currentProtocol === "vnc")
                            title: qsTr("Password")
                            showDivider: dlg.hadKeyringPassword

                            InlineInput {
                                id: passwordField
                                inputObjectName: "connectionPasswordField"
                                echoMode: dlg.showPassword ? TextInput.Normal : TextInput.Password
                                placeholder: dlg.hadKeyringPassword
                                    ? qsTr("Replace keyring password (leave blank to keep)")
                                    : qsTr("Password (stored in system keyring)")
                                onAccepted: dlg.submit()
                            }

                            Button {
                                implicitWidth: 34
                                implicitHeight: 34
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
                                        size: 14
                                        color: dlg.mutedColor
                                    }
                                }
                            }
                        }

                        ToggleRow {
                            visible: dlg.selectedCredMode === "custom" && (dlg.currentProtocol === "rdp" || dlg.currentProtocol === "vnc") && dlg.hadKeyringPassword
                            title: qsTr("Remove saved keyring password")
                            showDivider: false

                            ToggleSwitch {
                                checked: dlg.clearPasswordChecked
                                warnWhenChecked: true
                                accessibleLabel: qsTr("Remove saved keyring password")
                                onToggled: dlg.clearPasswordChecked = !dlg.clearPasswordChecked
                            }
                        }
                    }

                    // Tab 2: Options
                    ColumnLayout {
                        visible: dlg.activeTab === 2
                        Layout.fillWidth: true
                        spacing: 0

                        SettingRow {
                            visible: dlg.currentProtocol === "ssh"
                            title: qsTr("Extra SSH arguments")
                            description: qsTr("Appended to launched ssh commands")
                            showDivider: false

                            InlineInput {
                                id: extraArgsField
                                mono: true
                                placeholder: qsTr("Extra SSH args (e.g. -J bastion)")
                                onAccepted: dlg.submit()
                            }
                        }

                        ToggleRow {
                            visible: dlg.currentProtocol === "rdp"
                            title: qsTr("Fullscreen")
                            description: qsTr("Open sessions maximized without toolbar")

                            ToggleSwitch {
                                id: fullscreenCheck
                                accessibleLabel: qsTr("Fullscreen")
                                onToggled: checked = !checked
                            }
                        }

                        ToggleRow {
                            visible: dlg.currentProtocol === "rdp"
                            title: qsTr("Dynamic resolution")
                            description: qsTr("Resize the remote desktop when the window changes")

                            ToggleSwitch {
                                id: dynamicResCheck
                                accessibleLabel: qsTr("Dynamic resolution")
                                onToggled: checked = !checked
                            }
                        }

                        ToggleRow {
                            visible: dlg.currentProtocol === "rdp"
                            title: qsTr("Audio")
                            description: qsTr("Forward remote sound output to this machine")

                            ToggleSwitch {
                                id: audioCheck
                                accessibleLabel: qsTr("Audio")
                                onToggled: checked = !checked
                            }
                        }

                        ToggleRow {
                            visible: dlg.currentProtocol === "web"
                            title: qsTr("Use HTTPS")
                            description: qsTr("Default new web consoles to https://")

                            ToggleSwitch {
                                id: useTlsCheck
                                accessibleLabel: qsTr("Use HTTPS")
                                onToggled: {
                                    const prevDefault = String(backend.defaultPortFor(dlg.currentProtocol, checked))
                                    checked = !checked
                                    const trimmedPort = portField.text.trim()
                                    const hasScheme = /^https?:\/\//i.test(hostField.text.trim())
                                    if (!dlg.editing || (!hasScheme && (trimmedPort === "" || trimmedPort === prevDefault)))
                                        portField.text = String(backend.defaultPortFor(dlg.currentProtocol, checked))
                                }
                            }
                        }

                        ToggleRow {
                            visible: dlg.currentProtocol === "rdp" || dlg.currentProtocol === "web" || dlg.currentProtocol === "vnc"
                            title: qsTr("Ignore certificate errors")
                            description: qsTr("Bypass TLS certificate verification by default")
                            showDivider: false

                            ToggleSwitch {
                                id: ignoreCertCheck
                                warnWhenChecked: true
                                accessibleLabel: qsTr("Ignore certificate errors")
                                onToggled: checked = !checked
                            }
                        }
                    }

                    // Tab 3: Notes
                    ColumnLayout {
                        visible: dlg.activeTab === 3
                        Layout.fillWidth: true
                        Layout.topMargin: 12
                        spacing: 8

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: Math.max(220, notesField.implicitHeight + 16)
                            radius: Math.min(6, theme.radius)
                            color: dlg.fieldBg
                            border.width: notesField.activeFocus ? 1.5 : 1
                            border.color: notesField.activeFocus ? theme.accent : dlg.borderColor

                            TextArea {
                                id: notesField
                                anchors.fill: parent
                                anchors.margins: 8
                                topPadding: 4
                                bottomPadding: 4
                                leftPadding: 4
                                rightPadding: 4
                                background: null
                                placeholderText: qsTr("Notes")
                                wrapMode: TextEdit.Wrap
                                font.pixelSize: theme.fontPx(12)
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
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                Layout.topMargin: 11
                Layout.bottomMargin: 12
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    text: dlg.saveError
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    font.pixelSize: theme.fontPx(11)
                    color: theme.colors.red || theme.foreground
                }

                Button {
                    id: connCancelBtn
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
