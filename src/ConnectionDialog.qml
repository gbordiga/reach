import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "connectionDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    padding: 22
    Material.roundedScale: theme.radius
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection || theme.foreground
        border.width: 1
        radius: theme.radius
    }

    property bool editing: false
    property string editId: ""
    property bool hadKeyringPassword: false
    property bool clearPasswordChecked: false
    property string selectedCredMode: "inherit"
    property string selectedCredId: ""
    property string selectedGroup: ""
    property bool creatingFolder: false

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property string currentProtocol: protoBox.currentValue || "ssh"

    title: editing ? qsTr("Edit host") : qsTr("New host")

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
        creatingFolder = false
        newFolderField.text = ""
        nameField.text = ""
        protoBox.currentIndex = 0
        selectedGroup = (defaultGroup && !defaultGroup.startsWith("__")) ? defaultGroup : ""
        hostField.text = ""
        portField.text = String(backend.defaultPortFor("ssh", true))
        selectedCredMode = "inherit"
        selectedCredId = backend.allCredentials.length > 0 ? backend.allCredentials[0].id : ""
        userField.text = ""
        domainField.text = ""
        keyField.text = ""
        extraArgsField.text = ""
        passwordField.text = ""
        useTlsCheck.checked = true
        ignoreCertCheck.checked = false
        dynamicResCheck.checked = true
        audioCheck.checked = false
        fullscreenCheck.checked = false
        favCheck.checked = false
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
        creatingFolder = false
        newFolderField.text = ""
        nameField.text = conn.name || ""
        const protos = ["ssh", "rdp", "vnc", "web"]
        const pIdx = protos.indexOf(conn.protocol || "ssh")
        protoBox.currentIndex = pIdx >= 0 ? pIdx : 0
        selectedGroup = conn.group || ""
        hostField.text = conn.host || ""
        portField.text = String(conn.port || backend.defaultPortFor(conn.protocol || "ssh", conn.useTls !== false))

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
        favCheck.checked = !!conn.favorite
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
            favorite: favCheck.checked,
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

    contentItem: Flickable {
        id: connFlick
        readonly property bool overflowed: contentHeight > height + 1
        readonly property real maxViewport: Overlay.overlay ? Math.max(180, Overlay.overlay.height - 200) : 500
        implicitWidth: 560
        implicitHeight: Math.min(maxViewport, contentHeight)
        contentHeight: formLayout.implicitHeight + 16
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
            y: 8
            width: connFlick.width - (connFlick.overflowed ? 14 : 0)
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                TextField {
                    id: nameField
                    objectName: "dialogNameField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Name")
                    onAccepted: dlg.submit()
                }

                ComboBox {
                    id: protoBox
                    objectName: "dialogProtocolBox"
                    Layout.preferredWidth: 132
                    Material.roundedScale: theme.radius
                    textRole: "text"
                    valueRole: "value"
                    model: [
                        { text: "SSH", value: "ssh" },
                        { text: "RDP", value: "rdp" },
                        { text: "VNC", value: "vnc" },
                        { text: "Web", value: "web" }
                    ]
                    onActivated: {
                        portField.text = String(backend.defaultPortFor(currentValue, useTlsCheck.checked))
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                TextField {
                    id: hostField
                    objectName: "dialogHostField"
                    Layout.fillWidth: true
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
                spacing: 8

                IconGlyph {
                    name: "folder"
                    size: 14
                    color: dlg.selectedGroup !== "" ? theme.accent : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.55)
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
                    implicitWidth: 38
                    implicitHeight: 38
                    topInset: 0
                    bottomInset: 0
                    padding: 0
                    Material.roundedScale: theme.radius
                    Accessible.name: qsTr("New folder")
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("New folder")
                    onClicked: {
                        dlg.creatingFolder = !dlg.creatingFolder
                        if (dlg.creatingFolder)
                            newFolderField.forceActiveFocus()
                    }
                    contentItem: Item {
                        IconGlyph { anchors.centerIn: parent; name: "folder-plus"; size: 15; color: theme.accent }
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
                    implicitHeight: 36
                    topInset: 0
                    bottomInset: 0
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
                        font.pixelSize: 12
                        font.bold: true
                        color: theme.accentForeground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }

            // Centralized credential binding (not applicable to browser-opened Web consoles).
            Rectangle {
                objectName: "connectionCredBox"
                visible: dlg.currentProtocol !== "web"
                Layout.fillWidth: true
                implicitHeight: credBoxCol.implicitHeight + 24
                radius: Math.min(6, theme.radius)
                color: theme.colors.lighter_background || theme.background
                border.width: 1
                border.color: theme.colors.selection || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.16)

                ColumnLayout {
                    id: credBoxCol
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        IconGlyph {
                            name: "key"
                            size: 14
                            color: theme.accent
                        }

                        Label {
                            text: qsTr("Credential")
                            font.pixelSize: 12
                            font.bold: true
                        }

                        Item { Layout.fillWidth: true }

                        ComboBox {
                            id: credModeBox
                            Layout.preferredWidth: 230
                            Layout.preferredHeight: 36
                            font.pixelSize: 12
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

                    Label {
                        Layout.fillWidth: true
                        visible: dlg.selectedCredMode === "linked" && backend.allCredentials.length === 0
                        wrapMode: Text.Wrap
                        font.pixelSize: 11
                        color: theme.colors.orange || theme.foreground
                        text: qsTr("No credentials in this workspace yet. Add one in the Credentials view.")
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        visible: dlg.selectedCredMode === "custom" && dlg.currentProtocol !== "vnc"
                        spacing: 12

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

                    TextField {
                        id: keyField
                        Layout.fillWidth: true
                        visible: dlg.selectedCredMode === "custom" && dlg.currentProtocol === "ssh"
                        placeholderText: qsTr("SSH identity file (optional)")
                        onAccepted: dlg.submit()
                    }

                    TextField {
                        id: passwordField
                        objectName: "connectionPasswordField"
                        Layout.fillWidth: true
                        visible: dlg.selectedCredMode === "custom" && (dlg.currentProtocol === "rdp" || dlg.currentProtocol === "vnc")
                        echoMode: TextInput.Password
                        placeholderText: dlg.hadKeyringPassword
                            ? qsTr("Replace keyring password (leave blank to keep)")
                            : qsTr("Password (stored in system keyring)")
                        onAccepted: dlg.submit()
                    }

                    CheckBox {
                        visible: dlg.selectedCredMode === "custom" && (dlg.currentProtocol === "rdp" || dlg.currentProtocol === "vnc") && dlg.hadKeyringPassword
                        text: qsTr("Remove saved keyring password")
                        checked: dlg.clearPasswordChecked
                        onToggled: dlg.clearPasswordChecked = checked
                    }
                }
            }

            TextField {
                id: extraArgsField
                Layout.fillWidth: true
                visible: dlg.currentProtocol === "ssh"
                placeholderText: qsTr("Extra SSH args (e.g. -J bastion)")
                onAccepted: dlg.submit()
            }

            Flow {
                Layout.fillWidth: true
                spacing: 8

                CheckBox {
                    id: favCheck
                    text: qsTr("Favorite")
                }
                CheckBox {
                    id: useTlsCheck
                    visible: dlg.currentProtocol === "web"
                    text: qsTr("Use HTTPS")
                    onToggled: {
                        if (!dlg.editing)
                            portField.text = String(backend.defaultPortFor(dlg.currentProtocol, checked))
                    }
                }
                CheckBox {
                    id: ignoreCertCheck
                    visible: dlg.currentProtocol === "rdp" || dlg.currentProtocol === "web"
                    text: qsTr("Ignore certificate errors")
                }
                CheckBox {
                    id: dynamicResCheck
                    visible: dlg.currentProtocol === "rdp"
                    text: qsTr("Dynamic resolution")
                }
                CheckBox {
                    id: audioCheck
                    visible: dlg.currentProtocol === "rdp"
                    text: qsTr("Audio")
                }
                CheckBox {
                    id: fullscreenCheck
                    visible: dlg.currentProtocol === "rdp"
                    text: qsTr("Fullscreen")
                }
            }

            TextArea {
                id: notesField
                Layout.fillWidth: true
                Layout.preferredHeight: 68
                placeholderText: qsTr("Notes")
                wrapMode: TextEdit.Wrap
            }
        }
    }

    footer: Control {
        leftPadding: 22
        rightPadding: 22
        topPadding: 10
        bottomPadding: 18
        contentItem: RowLayout {
            spacing: 8
            LayoutMirroring.enabled: dlg.rightToLeft
            LayoutMirroring.childrenInherit: true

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
                    font.pixelSize: 13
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
                contentItem: Label {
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
