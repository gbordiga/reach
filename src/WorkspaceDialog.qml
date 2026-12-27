import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "workspaceDialog"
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
    property string selectedColor: "blue"
    property string selectedDefaultCredId: ""
    property bool isLinked: false
    property bool isReadOnly: false
    property bool isMissing: false
    property string filePath: ""

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.68)
    readonly property color borderColor: theme.colors.selection || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.16)
    readonly property color subtleBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.045 : 0.055)
    readonly property color warnColor: theme.colors.yellow || "#e5a00d"
    readonly property bool fieldsEditable: !editing || (!isReadOnly && !isMissing)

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

    title: editing ? qsTr("Edit workspace") : qsTr("New workspace")

    function openNew() {
        editing = false
        editId = ""
        nameField.text = ""
        selectedColor = "blue"
        selectedDefaultCredId = ""
        notesField.text = ""
        isLinked = false
        isReadOnly = false
        isMissing = false
        filePath = ""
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
        isMissing = !!ws.missing
        filePath = ws.filePath || ""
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
        if (editing)
            backend.updateWorkspace(editId, name, selectedColor, selectedDefaultCredId, notesField.text)
        else
            backend.createWorkspace(name, selectedColor, notesField.text)
        close()
    }

    onOpened: nameField.forceActiveFocus()

    contentItem: Item {
        implicitWidth: 420
        implicitHeight: wsCol.implicitHeight
        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: wsCol
            anchors.fill: parent
            spacing: 14

            Item { Layout.preferredHeight: 2 }

            TextField {
                id: nameField
                objectName: "wsNameField"
                Layout.fillWidth: true
                enabled: dlg.fieldsEditable
                placeholderText: qsTr("Workspace name (e.g. Homelab, Client A)")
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
                        delegate: Rectangle {
                            required property string modelData
                            readonly property bool chosen: dlg.selectedColor === modelData
                            Layout.preferredWidth: 26
                            Layout.preferredHeight: 26
                            radius: 13
                            color: dlg.colorHex(modelData)
                            border.width: chosen ? 2 : 0
                            border.color: theme.foreground

                            IconGlyph {
                                anchors.centerIn: parent
                                visible: chosen
                                name: "check"
                                size: 13
                                color: "white"
                                strokeWidth: 2.6
                            }

                            MouseArea {
                                anchors.fill: parent
                                enabled: dlg.fieldsEditable
                                cursorShape: dlg.fieldsEditable ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: dlg.selectedColor = modelData
                            }
                        }
                    }
                }
            }

            ComboBox {
                id: defaultCredBox
                Layout.fillWidth: true
                visible: dlg.editing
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

            TextArea {
                id: notesField
                Layout.fillWidth: true
                Layout.preferredHeight: 62
                enabled: dlg.fieldsEditable
                placeholderText: qsTr("Notes")
                wrapMode: TextEdit.Wrap
            }

            // Storage origin & file path card (shared linked file vs local user file).
            Rectangle {
                id: storageCard
                objectName: "wsStorageCard"
                Layout.fillWidth: true
                visible: dlg.editing && dlg.filePath !== ""
                implicitHeight: storageCol.implicitHeight + 20
                radius: Math.min(6, theme.radius)
                color: dlg.subtleBg
                border.width: 1
                border.color: dlg.isMissing
                    ? Qt.rgba(dlg.warnColor.r, dlg.warnColor.g, dlg.warnColor.b, 0.45)
                    : dlg.borderColor

                ColumnLayout {
                    id: storageCol
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 7

                        IconGlyph {
                            name: dlg.isMissing ? "alert" : (dlg.isLinked ? "link" : "file")
                            size: 13
                            color: dlg.isMissing ? dlg.warnColor : (dlg.isLinked ? theme.accent : dlg.mutedColor)
                        }

                        Label {
                            text: dlg.isLinked ? qsTr("Shared file") : qsTr("Local user file")
                            font.pixelSize: theme.fontPx(11)
                            font.bold: true
                            color: dlg.isLinked ? theme.accent : theme.foreground
                        }

                        Rectangle {
                            visible: dlg.isMissing
                            implicitWidth: missPill.implicitWidth + 10
                            implicitHeight: 16
                            radius: 3
                            color: Qt.rgba(dlg.warnColor.r, dlg.warnColor.g, dlg.warnColor.b, 0.2)
                            Label {
                                id: missPill
                                anchors.centerIn: parent
                                text: qsTr("Missing")
                                font.pixelSize: theme.fontPx(9)
                                font.bold: true
                                color: dlg.warnColor
                            }
                        }

                        Rectangle {
                            visible: !dlg.isMissing && dlg.isReadOnly
                            implicitWidth: roPill.implicitWidth + 10
                            implicitHeight: 16
                            radius: 3
                            color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.1)
                            Label {
                                id: roPill
                                anchors.centerIn: parent
                                text: qsTr("Read-only")
                                font.pixelSize: theme.fontPx(9)
                                font.bold: true
                                color: dlg.mutedColor
                            }
                        }

                        Item { Layout.fillWidth: true }
                    }

                    Label {
                        objectName: "wsFilePathLabel"
                        Layout.fillWidth: true
                        text: dlg.filePath
                        font.family: theme.monoFont
                        font.pixelSize: theme.fontPx(10)
                        color: dlg.mutedColor
                        wrapMode: Text.WrapAnywhere
                    }
                }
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
                contentItem: Label {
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
