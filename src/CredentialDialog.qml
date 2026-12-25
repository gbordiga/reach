import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "credentialDialog"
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
    property bool clearSecretChecked: false

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property string currentKind: kindBox.currentValue || "password"

    title: editing ? qsTr("Edit credential") : qsTr("New credential")

    function openNew() {
        editing = false
        editId = ""
        hadKeyringPassword = false
        clearSecretChecked = false
        nameField.text = ""
        kindBox.currentIndex = 0
        userField.text = ""
        domainField.text = ""
        keyField.text = ""
        secretField.text = ""
        notesField.text = ""
        open()
    }

    function openEdit(cred) {
        editing = true
        editId = cred.id || ""
        hadKeyringPassword = !!cred.hasKeyringPassword
        clearSecretChecked = false
        nameField.text = cred.name || ""
        const kinds = ["password", "ssh-key", "user"]
        const idx = kinds.indexOf(cred.kind || "password")
        kindBox.currentIndex = idx >= 0 ? idx : 0
        userField.text = cred.username || ""
        domainField.text = cred.domain || ""
        keyField.text = cred.keyFile || ""
        secretField.text = ""
        notesField.text = cred.notes || ""
        open()
    }

    function submit() {
        const name = nameField.text.trim()
        if (name === "") {
            nameField.forceActiveFocus()
            return
        }
        const payload = {
            name: name,
            kind: currentKind,
            username: userField.text.trim(),
            domain: domainField.text.trim(),
            keyFile: keyField.text.trim(),
            notes: notesField.text
        }
        if (editing)
            backend.updateCredential(editId, payload, secretField.text, clearSecretChecked)
        else
            backend.addCredential(payload, secretField.text)
        secretField.text = ""
        close()
    }

    onOpened: nameField.forceActiveFocus()

    contentItem: Flickable {
        id: credFlick
        readonly property bool overflowed: contentHeight > height + 1
        readonly property real maxViewport: Overlay.overlay ? Math.max(180, Overlay.overlay.height - 200) : 460
        implicitWidth: 480
        implicitHeight: Math.min(maxViewport, contentHeight)
        contentHeight: credForm.implicitHeight + 16
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: credForm
            y: 8
            width: credFlick.width - (credFlick.overflowed ? 14 : 0)
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                TextField {
                    id: nameField
                    objectName: "credNameField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Credential name")
                    onAccepted: dlg.submit()
                }

                ComboBox {
                    id: kindBox
                    Layout.preferredWidth: 144
                    Material.roundedScale: theme.radius
                    textRole: "text"
                    valueRole: "value"
                    model: [
                        { text: qsTr("Password"), value: "password" },
                        { text: qsTr("SSH key"), value: "ssh-key" },
                        { text: qsTr("Username"), value: "user" }
                    ]
                }
            }

            RowLayout {
                Layout.fillWidth: true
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
                    placeholderText: qsTr("Domain (optional)")
                    onAccepted: dlg.submit()
                }
            }

            TextField {
                id: keyField
                Layout.fillWidth: true
                visible: dlg.currentKind === "ssh-key"
                placeholderText: qsTr("SSH identity file (e.g. ~/.ssh/id_ed25519)")
                onAccepted: dlg.submit()
            }

            TextField {
                id: secretField
                Layout.fillWidth: true
                visible: dlg.currentKind === "password"
                echoMode: TextInput.Password
                placeholderText: dlg.hadKeyringPassword
                    ? qsTr("Replace keyring password (leave blank to keep)")
                    : qsTr("Password (stored in system keyring)")
                onAccepted: dlg.submit()
            }

            CheckBox {
                visible: dlg.currentKind === "password" && dlg.hadKeyringPassword
                text: qsTr("Remove saved keyring password")
                checked: dlg.clearSecretChecked
                onToggled: dlg.clearSecretChecked = checked
            }

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: 11
                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.65)
                text: qsTr("Secrets are never written to the workspace JSON file. They live in your OS keyring via secret-tool.")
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
                id: credCancelBtn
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
                    text: credCancelBtn.text
                    font.pixelSize: 13
                    color: theme.foreground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            Button {
                id: saveCredBtn
                objectName: "credSaveButton"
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
                    opacity: !saveCredBtn.enabled ? 0.45 : (saveCredBtn.down ? 0.84 : (saveCredBtn.hovered ? 0.92 : 1.0))
                }
                contentItem: Label {
                    text: saveCredBtn.text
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
