import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "connectionDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    padding: 20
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

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property string currentProtocol: protoBox.currentValue || "ssh"

    title: editing ? qsTr("Edit connection") : qsTr("New connection")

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
        open()
    }

    function openEdit(conn) {
        editing = true
        editId = conn.id || ""
        hadKeyringPassword = !!conn.hasKeyringPassword
        clearPasswordChecked = false
        nameField.text = conn.name || ""
        const protos = ["ssh", "rdp", "vnc", "web", "vmware"]
        const idx = protos.indexOf(conn.protocol || "ssh")
        protoBox.currentIndex = idx >= 0 ? idx : 0
        groupField.text = conn.group || ""
        hostField.text = conn.host || ""
        portField.text = String(conn.port || backend.defaultPortFor(conn.protocol || "ssh", conn.useTls !== false))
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
            username: userField.text.trim(),
            domain: domainField.text.trim(),
            keyFile: keyField.text.trim(),
            extraArgs: extraArgsField.text.trim(),
            useTls: useTlsCheck.checked,
            ignoreCert: ignoreCertCheck.checked,
            dynamicRes: dynamicResCheck.checked,
            audio: audioCheck.checked,
            fullscreen: fullscreenCheck.checked,
            favorite: favCheck.checked,
            notes: notesField.text
        }
        if (editing)
            backend.updateConnection(editId, payload, passwordField.text, clearPasswordChecked)
        else
            backend.addConnection(payload, passwordField.text)
        passwordField.text = ""
        close()
    }

    onOpened: nameField.forceActiveFocus()

    contentItem: Flickable {
        implicitWidth: 540
        implicitHeight: Math.min(520, formLayout.implicitHeight + 16)
        contentHeight: formLayout.implicitHeight + 16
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
                    Layout.preferredWidth: 130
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

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                TextField {
                    id: groupField
                    objectName: "dialogGroupField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Group (e.g. Cloud / Production)")
                    onAccepted: dlg.submit()
                }

                TextField {
                    id: userField
                    objectName: "dialogUserField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Username")
                    onAccepted: dlg.submit()
                }
            }

            TextField {
                id: domainField
                Layout.fillWidth: true
                visible: dlg.currentProtocol === "rdp"
                placeholderText: qsTr("Domain (optional)")
                onAccepted: dlg.submit()
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                visible: dlg.currentProtocol === "ssh"

                TextField {
                    id: keyField
                    Layout.fillWidth: true
                    placeholderText: qsTr("SSH identity file (optional)")
                    onAccepted: dlg.submit()
                }

                TextField {
                    id: extraArgsField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Extra SSH args (e.g. -J bastion)")
                    onAccepted: dlg.submit()
                }
            }

            TextField {
                id: passwordField
                Layout.fillWidth: true
                visible: dlg.currentProtocol === "rdp"
                echoMode: TextInput.Password
                placeholderText: dlg.hadKeyringPassword
                    ? qsTr("Replace keyring password (leave blank to keep)")
                    : qsTr("Password (stored in system keyring)")
                onAccepted: dlg.submit()
            }

            CheckBox {
                id: clearPwdCheck
                visible: dlg.currentProtocol === "rdp" && dlg.hadKeyringPassword
                text: qsTr("Remove saved keyring password")
                checked: dlg.clearPasswordChecked
                onToggled: dlg.clearPasswordChecked = checked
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

    footer: RowLayout {
        spacing: 8
        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        Item { Layout.fillWidth: true }

        Button {
            text: qsTr("Cancel")
            flat: true
            Material.roundedScale: theme.radius
            onClicked: dlg.close()
        }

        Button {
            id: saveBtn
            objectName: "dialogSaveButton"
            text: dlg.editing ? qsTr("Save") : qsTr("Add")
            highlighted: true
            Material.roundedScale: theme.radius
            onClicked: dlg.submit()
            contentItem: Label {
                text: saveBtn.text
                font: saveBtn.font
                color: theme.accentForeground
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }
    }
}
