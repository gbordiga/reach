import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "credentialDialog"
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
    property bool clearSecretChecked: false
    property bool showPassword: false
    property string currentKind: "password"
    onCurrentKindChanged: if (currentKind !== "password") clearSecretChecked = false
    property string saveError: ""

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color dividerColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, Qt.platform.os === "windows" ? (theme.light ? 0.07 : 0.08) : 0.12)
    readonly property color borderColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, Qt.platform.os === "windows" ? 0.10 : (theme.light ? 0.18 : 0.22))
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.65 : 0.60)
    readonly property color sidebarBg: theme.colors.lighter_background || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.03 : 0.04)
    readonly property color subtleBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.05 : 0.07)
    readonly property color fieldBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.03 : 0.055)
    readonly property color warnColor: theme.colors.yellow || "#e5a00d"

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

    readonly property var tabMeta: [
        { title: qsTr("Identity"), subtitle: qsTr("Credential type, name, login account, and secret"), icon: "user" },
        { title: qsTr("Notes"), subtitle: qsTr("Optional documentation for this credential"), icon: "file" }
    ]

    Shortcut { sequence: "Ctrl+1"; enabled: dlg.opened; onActivated: dlg.activeTab = 0 }
    Shortcut { sequence: "Ctrl+2"; enabled: dlg.opened; onActivated: dlg.activeTab = 1 }
    Shortcut { sequence: "Ctrl+S"; enabled: dlg.opened; onActivated: dlg.submit() }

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
        property bool mono: false
        property string accessibleLabel: ""
        signal accepted()

        Layout.fillWidth: true
        Layout.minimumWidth: 120
        implicitWidth: 220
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
                selectByMouse: true
                clip: true
                Accessible.name: box.accessibleLabel
                onAccepted: box.accepted()

                Text {
                    anchors.fill: parent
                    visible: input.text === "" && box.placeholder !== ""
                    text: box.placeholder
                    color: dlg.mutedColor
                    font: input.font
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
            }
        }
    }

    function openNew() {
        activeTab = 0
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
        activeTab = 0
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

    function submit() {
        const name = nameField.text.trim()
        if (name === "") {
            activeTab = 0
            nameField.forceInputFocus()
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
        const submittedSecret = currentKind === "password" ? secretField.text : ""
        const removeSecret = editing && hadKeyringPassword && (currentKind !== "password" || clearSecretChecked)
        const saved = editing
            ? backend.updateCredential(editId, payload, submittedSecret, removeSecret)
            : backend.addCredential(payload, submittedSecret) !== ""
        if (!saved) {
            saveError = backend.statusMessage
            return
        }
        secretField.text = ""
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
                        name: dlg.headerIcon
                        size: 14
                        color: theme.accent
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1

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
        implicitWidth: Overlay.overlay ? Math.min(660, Math.max(520, Overlay.overlay.width - 48)) : 640
        implicitHeight: {
            const cap = Overlay.overlay ? Math.max(260, Overlay.overlay.height - 200) : 450
            return Math.min(cap, 430)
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

                    CategoryButton { tabIndex: 0; labelText: qsTr("Identity"); iconName: "user"; shortcutNum: 1 }
                    CategoryButton { tabIndex: 1; labelText: qsTr("Notes"); iconName: "file"; shortcutNum: 2 }

                    Item { Layout.fillHeight: true }

                    Label {
                        Layout.fillWidth: true
                        Layout.leftMargin: 6
                        Layout.rightMargin: 6
                        Layout.bottomMargin: 2
                        text: "Ctrl+1–2 · Ctrl+S"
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
                id: credFlick
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: width
                contentHeight: credCol.implicitHeight + 28
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                ColumnLayout {
                    id: credCol
                    x: 22
                    y: 16
                    width: credFlick.width - 44 - (credFlick.contentHeight > credFlick.height + 1 ? 10 : 0)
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

                    // Tab 0: Identity
                    ColumnLayout {
                        visible: dlg.activeTab === 0
                        Layout.fillWidth: true
                        spacing: 0

                        SettingRow {
                            title: qsTr("Credential kind")

                            Row {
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
                                        implicitHeight: 28
                                        radius: Math.min(5, theme.radius)
                                        color: active
                                            ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, theme.light ? 0.16 : 0.22)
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
                                            font.pixelSize: theme.fontPx(11)
                                            font.bold: kindPill.active
                                            color: kindPill.active ? theme.accent : dlg.mutedColor
                                        }
                                        MouseArea {
                                            id: kindMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                dlg.currentKind = kindPill.modelData.value
                                                if (dlg.currentKind !== "password")
                                                    secretField.text = ""
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        SettingRow {
                            title: qsTr("Credential name")

                            InlineInput {
                                id: nameField
                                inputObjectName: "credNameField"
                                placeholder: qsTr("Credential name")
                                accessibleLabel: qsTr("Credential name")
                                onAccepted: dlg.submit()
                            }
                        }

                        SettingRow {
                            title: qsTr("Username")

                            InlineInput {
                                id: userField
                                placeholder: qsTr("Username")
                                accessibleLabel: qsTr("Username")
                                onAccepted: dlg.submit()
                            }
                        }

                        SettingRow {
                            title: qsTr("Domain (optional)")
                            showDivider: dlg.currentKind !== "user"

                            InlineInput {
                                id: domainField
                                placeholder: qsTr("Domain (optional)")
                                onAccepted: dlg.submit()
                            }
                        }

                        SettingRow {
                            visible: dlg.currentKind === "ssh-key"
                            title: qsTr("SSH identity file")
                            showDivider: false

                            InlineInput {
                                id: keyField
                                mono: true
                                placeholder: qsTr("SSH identity file (e.g. ~/.ssh/id_ed25519)")
                                onAccepted: dlg.submit()
                            }
                        }

                        SettingRow {
                            visible: dlg.currentKind === "password"
                            title: qsTr("Password")
                            showDivider: dlg.hadKeyringPassword

                            InlineInput {
                                id: secretField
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
                            visible: dlg.currentKind === "password" && dlg.hadKeyringPassword
                            title: qsTr("Remove saved keyring password")
                            showDivider: false

                            ToggleSwitch {
                                checked: dlg.clearSecretChecked
                                warnWhenChecked: true
                                accessibleLabel: qsTr("Remove saved keyring password")
                                onToggled: dlg.clearSecretChecked = !dlg.clearSecretChecked
                            }
                        }

                        RowLayout {
                            visible: dlg.currentKind !== "user"
                            Layout.fillWidth: true
                            Layout.topMargin: 10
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

                    // Tab 1: Notes
                    ColumnLayout {
                        visible: dlg.activeTab === 1
                        Layout.fillWidth: true
                        Layout.topMargin: 12
                        spacing: 8

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: Math.max(190, notesField.implicitHeight + 16)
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
                    id: credCancelBtn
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
