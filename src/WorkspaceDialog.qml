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

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft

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
        open()
    }

    function openEdit(ws) {
        editing = true
        editId = ws.id || ""
        nameField.text = ws.name || ""
        selectedColor = ws.color || "blue"
        selectedDefaultCredId = ws.defaultCredentialId || ""
        notesField.text = ws.notes || ""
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
                placeholderText: qsTr("Workspace name (e.g. Homelab, Client A)")
                onAccepted: dlg.submit()
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6

                Label {
                    text: qsTr("Color tag")
                    font.pixelSize: theme.fontPx(11)
                    color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.68)
                }

                RowLayout {
                    spacing: 10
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
                                cursorShape: Qt.PointingHandCursor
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
