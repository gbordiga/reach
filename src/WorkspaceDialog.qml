import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "workspaceDialog"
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

    property bool editing: false
    property string editId: ""
    property string selectedColor: "blue"
    property string selectedDefaultCredId: ""
    property bool isLinked: false
    property bool isReadOnly: false
    property bool configuredReadOnly: false
    property bool isMissing: false
    property string filePath: ""
    property bool createExternal: false
    property string newFilePath: ""

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color dividerColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, Qt.platform.os === "windows" ? (theme.light ? 0.07 : 0.08) : 0.12)
    readonly property color borderColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, Qt.platform.os === "windows" ? 0.10 : (theme.light ? 0.18 : 0.22))
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.65 : 0.62)
    readonly property color cardBg: theme.colors.lighter_background || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.035 : 0.045)
    readonly property color subtleBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.05 : 0.06)
    readonly property color inputBg: Qt.rgba(theme.background.r, theme.background.g, theme.background.b, 0.55)
    readonly property color warnColor: theme.colors.yellow || "#e5a00d"
    readonly property bool fieldsEditable: !editing || (!isReadOnly && !isMissing)
    readonly property color activeColorHex: colorHex(selectedColor)
    readonly property string headerSubtitle: {
        if (editing)
            return isLinked ? qsTr("External file") : qsTr("Local (Uplink)")
        return createExternal ? qsTr("External file") : qsTr("Local (Uplink)")
    }

    Connections {
        target: backend
        function onNewWorkspaceFilePicked(path) {
            if (!dlg.opened || dlg.editing)
                return
            dlg.createExternal = true
            dlg.newFilePath = path
        }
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

    component CardActionButton: Rectangle {
        id: cab
        property string iconName: ""
        property string labelText: ""
        property bool accentStyle: true
        signal triggered()

        implicitHeight: 30
        implicitWidth: cabRow.implicitWidth + 22
        radius: Math.min(6, theme.radius)
        color: cab.accentStyle
            ? (cabMouse.pressed
                ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.22)
                : (cabMouse.containsMouse
                    ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                    : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.10)))
            : (cabMouse.pressed ? dlg.subtleBg : (cabMouse.containsMouse ? dlg.subtleBg : dlg.inputBg))
        border.width: 1
        border.color: cab.accentStyle
            ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, cabMouse.containsMouse ? 0.55 : 0.35)
            : dlg.borderColor

        RowLayout {
            id: cabRow
            anchors.centerIn: parent
            spacing: 6

            IconGlyph {
                visible: cab.iconName !== ""
                name: cab.iconName
                size: 12
                color: cab.accentStyle ? theme.accent : dlg.mutedColor
                Layout.alignment: Qt.AlignVCenter
            }

            Label {
                text: cab.labelText
                font.pixelSize: theme.fontPx(11)
                font.bold: true
                color: cab.accentStyle ? theme.accent : theme.foreground
                Layout.alignment: Qt.AlignVCenter
            }
        }

        MouseArea {
            id: cabMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: cab.triggered()
        }
    }

    function colorHex(name) {
        switch (name) {
        case "green": return theme.colors.green || "#587539"
        case "orange": return theme.colors.orange || "#b15c00"
        case "red": return theme.colors.red || "#e0265c"
        case "cyan": return theme.colors.cyan || "#007197"
        case "magenta": return theme.colors.magenta || "#9854f1"
        default: return theme.colors.blue || "#2a74d8"
        }
    }

    function openNew() {
        editing = false
        editId = ""
        nameField.text = ""
        selectedColor = "blue"
        selectedDefaultCredId = ""
        notesField.text = ""
        isLinked = false
        isReadOnly = false
        configuredReadOnly = false
        isMissing = false
        filePath = ""
        createExternal = false
        newFilePath = ""
        open()
    }

    function openEdit(ws) {
        editing = true
        editId = ws.id || ""
        nameField.text = ws.name || ""
        selectedColor = ws.color || "blue"
        selectedDefaultCredId = ws.defaultCredentialId || ""
        notesField.text = ws.notes || ""
        isLinked = !!ws.linked
        isReadOnly = !!ws.readOnly
        configuredReadOnly = !!ws.configuredReadOnly
        isMissing = !!ws.missing
        filePath = ws.filePath || ""
        createExternal = false
        newFilePath = ""
        let targetIdx = 0
        for (let i = 0; i < backend.allCredentials.length; ++i) {
            if (backend.allCredentials[i].id === selectedDefaultCredId) {
                targetIdx = i + 1
                break
            }
        }
        defaultCredBox.currentIndex = targetIdx
        open()
    }

    property string saveError: ""

    function submit() {
        if (!fieldsEditable) {
            close()
            return
        }
        const name = nameField.text.trim()
        if (name === "") {
            nameField.forceActiveFocus()
            return
        }
        if (!editing && createExternal && newFilePath === "") {
            backend.openPickNewWorkspaceFile(name)
            return
        }
        let saved
        if (editing)
            saved = backend.updateWorkspace(editId, name, selectedColor, selectedDefaultCredId, notesField.text)
        else if (createExternal)
            saved = backend.createSharedWorkspace(newFilePath, name, selectedColor, notesField.text) !== ""
        else
            saved = backend.createWorkspace(name, selectedColor, notesField.text) !== ""
        if (saved)
            close()
        else
            saveError = backend.statusMessage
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
                Layout.rightMargin: 14
                Layout.topMargin: 14
                Layout.bottomMargin: 12
                spacing: 12

                Rectangle {
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 32
                    Layout.alignment: Qt.AlignVCenter
                    radius: Math.min(7, theme.radius)
                    color: Qt.rgba(dlg.activeColorHex.r, dlg.activeColorHex.g, dlg.activeColorHex.b, 0.16)
                    border.width: 1
                    border.color: Qt.rgba(dlg.activeColorHex.r, dlg.activeColorHex.g, dlg.activeColorHex.b, 0.45)

                    IconGlyph {
                        anchors.centerIn: parent
                        name: "layers"
                        size: 15
                        color: dlg.activeColorHex
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Label {
                        Layout.fillWidth: true
                        text: dlg.editing ? qsTr("Workspace properties") : qsTr("New workspace")
                        font.pixelSize: theme.fontPx(15)
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 5

                        IconGlyph {
                            name: (dlg.editing ? dlg.isLinked : dlg.createExternal) ? "link" : "file"
                            size: 10
                            color: dlg.mutedColor
                            Layout.alignment: Qt.AlignVCenter
                        }

                        Label {
                            Layout.fillWidth: true
                            text: dlg.headerSubtitle
                            font.family: theme.monoFont
                            font.pixelSize: theme.fontPx(11)
                            color: dlg.mutedColor
                            elide: Text.ElideRight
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

    contentItem: Item {
        implicitWidth: 468
        implicitHeight: wsCol.implicitHeight + 30
        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: wsCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 18
            anchors.topMargin: 15
            anchors.bottomMargin: 15
            spacing: 12

            // Section 1: Identity (name, color tag, default credential, notes).
            SectionCard {
                sectionIcon: "layers"
                sectionTitle: qsTr("IDENTITY")

                TextField {
                    id: nameField
                    objectName: "wsNameField"
                    Layout.fillWidth: true
                    enabled: dlg.fieldsEditable
                    placeholderText: qsTr("Name")
                    onAccepted: dlg.submit()
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Label {
                        text: qsTr("Color tag")
                        font.pixelSize: theme.fontPx(11)
                        color: dlg.mutedColor
                    }

                    RowLayout {
                        spacing: 10
                        opacity: dlg.fieldsEditable ? 1.0 : 0.45

                        Repeater {
                            model: ["blue", "green", "orange", "red", "cyan", "magenta"]
                            delegate: Item {
                                required property string modelData
                                readonly property bool chosen: dlg.selectedColor === modelData
                                readonly property color swatchColor: dlg.colorHex(modelData)
                                Layout.preferredWidth: 30
                                Layout.preferredHeight: 30

                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 30
                                    height: 30
                                    radius: 15
                                    color: "transparent"
                                    border.width: chosen ? 1.5 : (swatchMouse.containsMouse ? 1 : 0)
                                    border.color: chosen ? swatchColor : dlg.borderColor
                                    visible: chosen || swatchMouse.containsMouse
                                }

                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 22
                                    height: 22
                                    radius: 11
                                    color: swatchColor

                                    IconGlyph {
                                        anchors.centerIn: parent
                                        visible: chosen
                                        name: "check"
                                        size: 12
                                        color: "white"
                                        strokeWidth: 2.8
                                    }
                                }

                                MouseArea {
                                    id: swatchMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    enabled: dlg.fieldsEditable
                                    cursorShape: dlg.fieldsEditable ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: dlg.selectedColor = modelData
                                }
                            }
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: dlg.editing
                    spacing: 4

                    Label {
                        text: qsTr("Default credential")
                        font.pixelSize: theme.fontPx(11)
                        color: dlg.mutedColor
                    }

                    ComboBox {
                        id: defaultCredBox
                        Layout.fillWidth: true
                        enabled: dlg.fieldsEditable
                        Material.roundedScale: theme.radius
                        textRole: "label"
                        valueRole: "id"
                        model: {
                            const items = [{ id: "", label: qsTr("No default credential") }]
                            for (let i = 0; i < backend.allCredentials.length; ++i) {
                                const c = backend.allCredentials[i]
                                items.push({ id: c.id, label: c.name + " (" + c.summary + ")" })
                            }
                            return items
                        }
                        onActivated: dlg.selectedDefaultCredId = currentValue
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    Label {
                        text: qsTr("Notes")
                        font.pixelSize: theme.fontPx(11)
                        color: dlg.mutedColor
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: Math.max(66, notesField.implicitHeight + 12)
                        radius: Math.min(6, theme.radius)
                        color: dlg.inputBg
                        border.width: 1
                        border.color: notesField.activeFocus ? theme.accent : dlg.borderColor
                        opacity: dlg.fieldsEditable ? 1.0 : 0.65

                        TextArea {
                            id: notesField
                            anchors.fill: parent
                            anchors.margins: 6
                            topPadding: 6
                            bottomPadding: 6
                            leftPadding: 8
                            rightPadding: 8
                            background: null
                            enabled: dlg.fieldsEditable
                            placeholderText: qsTr("Notes")
                            wrapMode: TextEdit.Wrap
                        }
                    }
                }
            }

            // Section 2: Storage (Location picker when creating, file card + actions when editing).
            SectionCard {
                id: storageCard
                objectName: "wsStorageCard"
                visible: !dlg.editing || dlg.filePath !== ""
                sectionIcon: dlg.isMissing ? "alert" : ((dlg.editing ? dlg.isLinked : dlg.createExternal) ? "link" : "file")
                sectionTitle: qsTr("STORAGE")

                headerRight: Row {
                    spacing: 6
                    visible: dlg.editing && (dlg.isMissing || dlg.isReadOnly)

                    Rectangle {
                        visible: dlg.isMissing
                        implicitWidth: missPill.implicitWidth + 10
                        implicitHeight: 18
                        radius: 4
                        color: Qt.rgba(dlg.warnColor.r, dlg.warnColor.g, dlg.warnColor.b, 0.16)
                        border.width: 1
                        border.color: Qt.rgba(dlg.warnColor.r, dlg.warnColor.g, dlg.warnColor.b, 0.40)

                        Label {
                            id: missPill
                            anchors.centerIn: parent
                            text: qsTr("Missing")
                            font.pixelSize: theme.fontPx(10)
                            font.bold: true
                            color: dlg.warnColor
                        }
                    }

                    Rectangle {
                        visible: !dlg.isMissing && dlg.isReadOnly
                        implicitWidth: roPill.implicitWidth + 10
                        implicitHeight: 18
                        radius: 4
                        color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                        border.width: 1
                        border.color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.16)

                        Label {
                            id: roPill
                            anchors.centerIn: parent
                            text: qsTr("Read-only")
                            font.pixelSize: theme.fontPx(10)
                            font.bold: true
                            color: dlg.mutedColor
                        }
                    }
                }

                // New workspace mode: choose Local vs External file.
                RowLayout {
                    Layout.fillWidth: true
                    visible: !dlg.editing
                    spacing: 8

                    Repeater {
                        model: [
                            { external: false, label: qsTr("Local (Uplink)"), desc: qsTr("Stored in app config"), icon: "file" },
                            { external: true, label: qsTr("External file…"), desc: qsTr("Pick any folder"), icon: "link" }
                        ]
                        delegate: Rectangle {
                            id: locTile
                            required property var modelData
                            readonly property bool chosen: dlg.createExternal === modelData.external

                            Layout.fillWidth: true
                            implicitHeight: 54
                            radius: Math.min(6, theme.radius)
                            color: chosen
                                ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.12)
                                : (locMouse.containsMouse ? dlg.subtleBg : dlg.inputBg)
                            border.width: 1
                            border.color: chosen ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.55) : dlg.borderColor

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 9

                                Item {
                                    Layout.preferredWidth: 16
                                    Layout.preferredHeight: 16
                                    Layout.alignment: Qt.AlignVCenter
                                    IconGlyph {
                                        anchors.centerIn: parent
                                        name: locTile.modelData.icon
                                        size: 14
                                        color: locTile.chosen ? theme.accent : dlg.mutedColor
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.alignment: Qt.AlignVCenter
                                    spacing: 1

                                    Label {
                                        Layout.fillWidth: true
                                        text: locTile.modelData.label
                                        font.pixelSize: theme.fontPx(12)
                                        font.bold: locTile.chosen
                                        color: locTile.chosen ? theme.foreground : dlg.mutedColor
                                        elide: Text.ElideRight
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: locTile.modelData.desc
                                        font.pixelSize: theme.fontPx(10)
                                        color: dlg.mutedColor
                                        elide: Text.ElideRight
                                    }
                                }

                                Rectangle {
                                    Layout.preferredWidth: 15
                                    Layout.preferredHeight: 15
                                    Layout.alignment: Qt.AlignVCenter
                                    radius: 7.5
                                    color: locTile.chosen ? theme.accent : "transparent"
                                    border.width: 1.5
                                    border.color: locTile.chosen ? theme.accent : dlg.borderColor

                                    Rectangle {
                                        anchors.centerIn: parent
                                        visible: locTile.chosen
                                        width: 5
                                        height: 5
                                        radius: 2.5
                                        color: theme.accentForeground
                                    }
                                }
                            }

                            MouseArea {
                                id: locMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    dlg.createExternal = locTile.modelData.external
                                    if (locTile.modelData.external && dlg.newFilePath === "")
                                        backend.openPickNewWorkspaceFile(nameField.text.trim())
                                }
                            }
                        }
                    }
                }

                // New workspace mode: chosen file path bar.
                Rectangle {
                    Layout.fillWidth: true
                    visible: !dlg.editing && dlg.createExternal
                    implicitHeight: 36
                    radius: Math.min(6, theme.radius)
                    color: dlg.inputBg
                    border.width: 1
                    border.color: dlg.borderColor

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 6
                        spacing: 8

                        Label {
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignVCenter
                            text: dlg.newFilePath !== "" ? dlg.newFilePath : qsTr("No file selected yet")
                            font.family: theme.monoFont
                            font.pixelSize: theme.fontPx(10)
                            color: dlg.newFilePath !== "" ? theme.foreground : dlg.mutedColor
                            elide: Text.ElideMiddle
                        }

                        CardActionButton {
                            Layout.alignment: Qt.AlignVCenter
                            implicitHeight: 24
                            accentStyle: true
                            labelText: qsTr("Change…")
                            onTriggered: backend.openPickNewWorkspaceFile(nameField.text.trim())
                        }
                    }
                }

                // Edit mode: storage origin summary + recessed path box with inline copy button.
                RowLayout {
                    Layout.fillWidth: true
                    visible: dlg.editing && dlg.filePath !== ""
                    spacing: 8

                    Label {
                        Layout.fillWidth: true
                        text: dlg.isLinked ? qsTr("External file") : qsTr("Local (Uplink)")
                        font.pixelSize: theme.fontPx(12)
                        font.bold: true
                        color: dlg.isLinked ? theme.accent : theme.foreground
                    }

                    CardActionButton {
                        visible: !dlg.isMissing && !dlg.isLinked
                        iconName: "folder-move"
                        labelText: qsTr("Move to file…")
                        accentStyle: true
                        onTriggered: {
                            dlg.close()
                            backend.openMoveWorkspaceToSharedPicker()
                        }
                    }

                    CardActionButton {
                        visible: !dlg.isMissing && dlg.isLinked
                        iconName: dlg.configuredReadOnly ? "edit" : "lock"
                        labelText: dlg.configuredReadOnly ? qsTr("Allow editing") : qsTr("Set read-only")
                        accentStyle: false
                        onTriggered: {
                            const nextRo = !dlg.configuredReadOnly
                            if (!backend.setWorkspaceReadOnly(dlg.editId, nextRo))
                                return
                            dlg.configuredReadOnly = nextRo
                            let updatedRo = nextRo
                            for (let i = 0; i < backend.workspaces.length; ++i) {
                                if (backend.workspaces[i].id === dlg.editId) {
                                    updatedRo = !!backend.workspaces[i].readOnly
                                    break
                                }
                            }
                            dlg.isReadOnly = updatedRo
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    visible: dlg.editing && dlg.filePath !== ""
                    implicitHeight: Math.max(36, pathRow.implicitHeight + 12)
                    radius: Math.min(6, theme.radius)
                    color: dlg.inputBg
                    border.width: 1
                    border.color: dlg.isMissing
                        ? Qt.rgba(dlg.warnColor.r, dlg.warnColor.g, dlg.warnColor.b, 0.45)
                        : dlg.borderColor

                    RowLayout {
                        id: pathRow
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 6
                        anchors.topMargin: 6
                        anchors.bottomMargin: 6
                        spacing: 8

                        Label {
                            objectName: "wsFilePathLabel"
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignVCenter
                            text: dlg.filePath
                            font.family: theme.monoFont
                            font.pixelSize: theme.fontPx(10)
                            color: dlg.mutedColor
                            wrapMode: Text.WrapAnywhere
                        }

                        Button {
                            id: copyPathBtn
                            flat: true
                            Layout.preferredWidth: 26
                            Layout.preferredHeight: 26
                            Layout.alignment: Qt.AlignVCenter
                            topInset: 0
                            bottomInset: 0
                            padding: 0
                            focusPolicy: Qt.NoFocus
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Copy path")
                            onClicked: backend.copyFilePath(dlg.filePath)
                            background: Rectangle {
                                radius: Math.min(4, theme.radius)
                                color: copyPathBtn.hovered ? dlg.subtleBg : "transparent"
                            }
                            contentItem: Item {
                                IconGlyph {
                                    anchors.centerIn: parent
                                    name: "copy"
                                    size: 12
                                    color: copyPathBtn.hovered ? theme.foreground : dlg.mutedColor
                                }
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
                    id: wsCancelBtn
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
                        text: wsCancelBtn.text
                        font.pixelSize: theme.fontPx(12)
                        color: theme.foreground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }

                Button {
                    id: saveWsBtn
                    visible: dlg.fieldsEditable
                    text: dlg.editing ? qsTr("Save") : qsTr("Create")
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
                        opacity: !saveWsBtn.enabled ? 0.45 : (saveWsBtn.down ? 0.84 : (saveWsBtn.hovered ? 0.92 : 1.0))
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
                            text: saveWsBtn.text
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
