import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "credentialDialog"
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
    property bool clearSecretChecked: false
    property bool showPassword: false
    property string currentKind: "password"

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color dividerColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)
    readonly property color borderColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.18 : 0.22)
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.65 : 0.62)
    readonly property color cardBg: theme.colors.lighter_background || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.035 : 0.045)
    readonly property color subtleBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.05 : 0.06)

    readonly property string headerIcon: {
        switch (currentKind) {
        case "ssh-key": return "key"
        case "user": return "user"
        default: return "lock"
        }
    }

    readonly property string livePreviewText: {
        const u = userField.text.trim()
        const d = domainField.text.trim()
        if (u !== "" && d !== "")
            return d + "\\" + u
        if (u !== "")
            return u
        if (currentKind === "ssh-key")
            return keyField.text.trim() !== "" ? keyField.text.trim() : qsTr("SSH key")
        if (currentKind === "user")
            return qsTr("Username")
        return qsTr("Password")
    }

    component CredCard: Rectangle {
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
                    spacing: 4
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

    function openNew() {
        editing = false
        editId = ""
        hadKeyringPassword = false
        clearSecretChecked = false
        showPassword = false
        nameField.text = ""
        currentKind = "password"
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
        showPassword = false
        nameField.text = cred.name || ""
        const kinds = ["password", "ssh-key", "user"]
        currentKind = kinds.indexOf(cred.kind || "password") >= 0 ? cred.kind : "password"
        userField.text = cred.username || ""
        domainField.text = cred.domain || ""
        keyField.text = cred.keyFile || ""
        secretField.text = ""
        notesField.text = cred.notes || ""
        open()
    }

    property string saveError: ""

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
        const saved = editing
            ? backend.updateCredential(editId, payload, secretField.text, clearSecretChecked)
            : backend.addCredential(payload, secretField.text) !== ""
        if (!saved) {
            saveError = backend.statusMessage
            return
        }
        secretField.text = ""
        close()
    }

    onOpened: {
        saveError = ""
        nameField.forceActiveFocus()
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
                        name: dlg.headerIcon
                        size: 15
                        color: theme.accent
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Label {
                        Layout.fillWidth: true
                        text: dlg.editing ? qsTr("Edit credential") : qsTr("New credential")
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
        id: credFlick
        readonly property bool overflowed: contentHeight > height + 1
        readonly property real maxViewport: Overlay.overlay ? Math.max(120, Overlay.overlay.height - 210) : 460
        implicitWidth: 540
        implicitHeight: Math.min(maxViewport, contentHeight)
        contentHeight: credForm.implicitHeight + 24
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: credForm
            x: 18
            y: 12
            width: credFlick.width - 36 - (credFlick.overflowed ? 12 : 0)
            spacing: 12

            CredCard {
                sectionIcon: "user"
                sectionTitle: qsTr("IDENTITY")

                headerRight: Row {
                    spacing: 4
                    Repeater {
                        model: [
                            { text: qsTr("Password"), value: "password" },
                            { text: qsTr("SSH key"), value: "ssh-key" },
                            { text: qsTr("Username"), value: "user" }
                        ]
                        delegate: Rectangle {
                            id: kindPill
                            required property var modelData
                            readonly property bool active: dlg.currentKind === modelData.value
                            implicitWidth: kindLbl.implicitWidth + 16
                            implicitHeight: 24
                            radius: Math.min(4, theme.radius)
                            color: active
                                ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.18)
                                : (kindMouse.containsMouse ? dlg.subtleBg : "transparent")
                            border.width: 1
                            border.color: active ? theme.accent : dlg.borderColor

                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.text
                            Accessible.checked: active

                            Label {
                                id: kindLbl
                                anchors.centerIn: parent
                                text: kindPill.modelData.text
                                font.pixelSize: theme.fontPx(10)
                                font.bold: true
                                color: kindPill.active ? theme.accent : dlg.mutedColor
                            }
                            MouseArea {
                                id: kindMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: dlg.currentKind = kindPill.modelData.value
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
                        objectName: "credNameField"
                        Layout.fillWidth: true
                        placeholderText: qsTr("Credential name")
                        onAccepted: dlg.submit()
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    IconGlyph {
                        name: "user"
                        size: 14
                        color: dlg.mutedColor
                        Layout.alignment: Qt.AlignVCenter
                    }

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
            }

            CredCard {
                sectionIcon: dlg.currentKind === "ssh-key" ? "key" : "lock"
                sectionTitle: qsTr("SECRET")
                visible: dlg.currentKind !== "user"

                RowLayout {
                    Layout.fillWidth: true
                    visible: dlg.currentKind === "ssh-key"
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
                        placeholderText: qsTr("SSH identity file (e.g. ~/.ssh/id_ed25519)")
                        onAccepted: dlg.submit()
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: dlg.currentKind === "password"
                    spacing: 8

                    IconGlyph {
                        name: "lock"
                        size: 14
                        color: dlg.mutedColor
                        Layout.alignment: Qt.AlignVCenter
                    }

                    TextField {
                        id: secretField
                        Layout.fillWidth: true
                        echoMode: dlg.showPassword ? TextInput.Normal : TextInput.Password
                        placeholderText: dlg.hadKeyringPassword
                            ? qsTr("Replace keyring password (leave blank to keep)")
                            : qsTr("Password (stored in system keyring)")
                        onAccepted: dlg.submit()
                    }

                    Button {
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
                    visible: dlg.currentKind === "password" && dlg.hadKeyringPassword
                    text: qsTr("Remove saved keyring password")
                    padding: 0
                    checked: dlg.clearSecretChecked
                    onToggled: dlg.clearSecretChecked = checked
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    IconGlyph {
                        name: "lock"
                        size: 12
                        color: dlg.mutedColor
                        Layout.alignment: Qt.AlignTop
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: theme.fontPx(11)
                        color: dlg.mutedColor
                        text: qsTr("Secrets are never written to the workspace JSON file. They live in your OS keyring via secret-tool.")
                    }
                }
            }

            CredCard {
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

                Label {
                    Layout.fillWidth: true
                    text: dlg.saveError
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    font.pixelSize: theme.fontPx(11)
                    color: theme.colors.red || theme.foreground
                }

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
                        font.pixelSize: theme.fontPx(12)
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
                    contentItem: RowLayout {
                        spacing: 6
                        IconGlyph {
                            name: "check"
                            size: 13
                            color: theme.accentForeground
                            Layout.alignment: Qt.AlignVCenter
                        }
                        Label {
                            text: saveCredBtn.text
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
