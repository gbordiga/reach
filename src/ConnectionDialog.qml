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

    function openNew(defaultGroup) {
        editing = false
        editId = ""
        hadKeyringPassword = false
        clearPasswordChecked = false
        nameField.text = ""
        protoBox.currentIndex = 0
        groupField.text = (defaultGroup && !defaultGroup.startsWith("__")) ? defaultGroup : ""
        hostField.text = ""
        portField.text = String(backend.defaultPortFor("ssh", true))
        selectedCredMode = "inherit"
        credModeBox.currentIndex = 0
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
        syncCredBox()
        open()
    }

    function openEdit(conn) {
        editing = true
        editId = conn.id || ""
        hadKeyringPassword = !!conn.hasKeyringPassword
        clearPasswordChecked = false
        nameField.text = conn.name || ""
        const protos = ["ssh", "rdp", "vnc", "web", "vmware"]
        const pIdx = protos.indexOf(conn.protocol || "ssh")
        protoBox.currentIndex = pIdx >= 0 ? pIdx : 0
        groupField.text = conn.group || ""
        hostField.text = conn.host || ""
        portField.text = String(conn.port || backend.defaultPortFor(conn.protocol || "ssh", conn.useTls !== false))

        const modes = ["inherit", "linked", "custom", "none"]
        selectedCredMode = modes.indexOf(conn.credentialMode || "inherit") >= 0 ? conn.credentialMode : "inherit"
        credModeBox.currentIndex = modes.indexOf(selectedCredMode)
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
        syncCredBox()
        open()
    }

    function submit() {
        const host = hostField.text.trim()
        if (host === "") {
            hostField.forceActiveFocus()
            return
        }
        const parsedPort = parseInt(portField.text.trim(), 10)
        const payload = {
            name: nameField.text.trim() || host,
            protocol: currentProtocol,
            group: groupField.text.trim(),
            host: host,
            port: isNaN(parsedPort) ? backend.defaultPortFor(currentProtocol, useTlsCheck.checked) : parsedPort,
            credentialMode: selectedCredMode,
            credentialId: selectedCredMode === "linked" ? selectedCredId : "",
            username: selectedCredMode === "custom" ? userField.text.trim() : "",
            domain: selectedCredMode === "custom" ? domainField.text.trim() : "",
            keyFile: selectedCredMode === "custom" ? keyField.text.trim() : "",
            extraArgs: extraArgsField.text.trim(),
            useTls: useTlsCheck.checked,
            ignoreCert: ignoreCertCheck.checked,
            dynamicRes: dynamicResCheck.checked,
            audio: audioCheck.checked,
            fullscreen: fullscreenCheck.checked,
            favorite: favCheck.checked,
            notes: notesField.text
        }
        const removePwd = clearPasswordChecked || (editing && hadKeyringPassword && selectedCredMode !== "custom")
        if (editing)
            backend.updateConnection(editId, payload, passwordField.text, removePwd)
        else
            backend.addConnection(payload, passwordField.text)
        passwordField.text = ""
        close()
    }

    onOpened: nameField.forceActiveFocus()

    contentItem: Flickable {
        implicitWidth: 560
        implicitHeight: Math.min(540, formLayout.implicitHeight + 18)
        contentHeight: formLayout.implicitHeight + 18
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: formLayout
            y: 12
            width: parent.width
            spacing: 12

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
                        { text: "Web", value: "web" },
                        { text: "VMware", value: "vmware" }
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
                    placeholderText: qsTr("Port")
                    inputMethodHints: Qt.ImhDigitsOnly
                    onAccepted: dlg.submit()
                }
            }

            TextField {
                id: groupField
                objectName: "dialogGroupField"
                Layout.fillWidth: true
                placeholderText: qsTr("Group (use / for nested folders, e.g. Cloud / Production)")
                onAccepted: dlg.submit()
            }

            // Centralized credential binding.
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: credBoxCol.implicitHeight + 20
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
                        visible: dlg.selectedCredMode === "custom"
                        spacing: 12

                        TextField {
                            id: userField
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
                        Layout.fillWidth: true
                        visible: dlg.selectedCredMode === "custom" && dlg.currentProtocol === "rdp"
                        echoMode: TextInput.Password
                        placeholderText: dlg.hadKeyringPassword
                            ? qsTr("Replace keyring password (leave blank to keep)")
                            : qsTr("Password (stored in system keyring)")
                        onAccepted: dlg.submit()
                    }

                    CheckBox {
                        visible: dlg.selectedCredMode === "custom" && dlg.currentProtocol === "rdp" && dlg.hadKeyringPassword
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
                    visible: dlg.currentProtocol === "web" || dlg.currentProtocol === "vmware"
                    text: qsTr("Use HTTPS")
                    onToggled: {
                        if (!dlg.editing)
                            portField.text = String(backend.defaultPortFor(dlg.currentProtocol, checked))
                    }
                }
                CheckBox {
                    id: ignoreCertCheck
                    visible: dlg.currentProtocol === "rdp" || dlg.currentProtocol === "web" || dlg.currentProtocol === "vmware"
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
