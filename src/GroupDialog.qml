import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "groupDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    Overlay.modal: Rectangle { color: theme.light ? Qt.rgba(0, 0, 0, 0.30) : Qt.rgba(0, 0, 0, 0.58) }
    padding: 22
    Material.roundedScale: theme.radius
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection || theme.foreground
        border.width: 1
        radius: theme.radius
    }

    property bool renaming: false
    property string targetPath: ""
    property string selectedParent: ""
    property string selectedCredId: ""
    property string selectedDeviceType: ""
    property bool selectFilterAfterCreate: true

    signal folderCreated(string fullPath)

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color borderColor: theme.colors.selection || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.16)
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.68 : 0.66)

    title: renaming ? qsTr("Rename folder") : qsTr("New folder")

    function buildParentModel() {
        const items = [{ path: "", label: qsTr("Top level") }]
        for (let i = 0; i < backend.groups.length; ++i) {
            const g = backend.groups[i]
            const indent = "   ".repeat(g.depth)
            const branch = g.depth > 0 ? "└ " : ""
            items.push({ path: g.path, label: indent + branch + g.label })
        }
        return items
    }

    function openCreate(defaultParent, autoSelectInSidebar) {
        renaming = false
        targetPath = ""
        selectFilterAfterCreate = autoSelectInSidebar !== false
        const p = (defaultParent && !defaultParent.startsWith("__")) ? defaultParent : ""
        selectedParent = p
        selectedCredId = ""
        selectedDeviceType = ""
        nameField.text = ""
        parentBox.model = buildParentModel()
        let pIdx = 0
        for (let i = 0; i < parentBox.model.length; ++i) {
            if (parentBox.model[i].path === p) {
                pIdx = i
                break
            }
        }
        parentBox.currentIndex = pIdx
        credBox.currentIndex = 0
        grpTypeBox.syncIndex()
        open()
    }

    function openRename(groupPath) {
        renaming = true
        targetPath = groupPath || ""
        const parts = targetPath.split(" / ")
        selectedParent = parts.length > 1 ? parts.slice(0, parts.length - 1).join(" / ") : ""
        nameField.text = parts[parts.length - 1] || ""
        open()
    }

    function submit() {
        const clean = nameField.text.trim()
        if (clean === "") {
            nameField.forceActiveFocus()
            return
        }
        if (renaming) {
            if (backend.renameGroup(targetPath, clean))
                close()
        } else {
            const created = backend.createGroup(selectedParent, clean, selectedCredId, selectedDeviceType)
            if (created !== "") {
                if (selectFilterAfterCreate)
                    backend.setGroupFilter(created)
                folderCreated(created)
                close()
            }
        }
    }

    onOpened: {
        nameField.forceActiveFocus()
        if (renaming)
            nameField.selectAll()
    }

    contentItem: Item {
        implicitWidth: 420
        implicitHeight: grpCol.implicitHeight + 8
        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: grpCol
            anchors.left: parent.left
            anchors.right: parent.right
            y: 4
            spacing: 12

            RowLayout {
                visible: dlg.renaming && dlg.selectedParent !== ""
                spacing: 6
                IconGlyph { name: "folder"; size: 13; color: theme.accent }
                Label {
                    Layout.fillWidth: true
                    text: dlg.selectedParent
                    font.pixelSize: theme.fontPx(12)
                    color: dlg.mutedColor
                    elide: Text.ElideRight
                }
            }

            TextField {
                id: nameField
                objectName: "groupNameField"
                Layout.fillWidth: true
                placeholderText: qsTr("Folder name")
                onAccepted: dlg.submit()
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: !dlg.renaming
                spacing: 6

                Label {
                    text: qsTr("Parent folder")
                    font.pixelSize: theme.fontPx(11)
                    color: dlg.mutedColor
                }

                ComboBox {
                    id: parentBox
                    Layout.fillWidth: true
                    Material.roundedScale: theme.radius
                    textRole: "label"
                    valueRole: "path"
                    onActivated: dlg.selectedParent = currentValue
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: !dlg.renaming
                spacing: 6

                Label {
                    text: qsTr("Default icon (optional)")
                    font.pixelSize: theme.fontPx(11)
                    color: dlg.mutedColor
                }

                DeviceTypePicker {
                    id: grpTypeBox
                    objectName: "groupDeviceTypeBox"
                    Layout.fillWidth: true
                    selectedType: dlg.selectedDeviceType
                    emptyLabel: qsTr("None (folder icon / inherit)")
                    emptyIcon: "folder"
                    mutedColor: dlg.mutedColor
                    borderColor: dlg.borderColor
                    onTypeSelected: function(deviceType) { dlg.selectedDeviceType = deviceType }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: !dlg.renaming
                spacing: 6

                Label {
                    text: qsTr("Default credential (optional)")
                    font.pixelSize: theme.fontPx(11)
                    color: dlg.mutedColor
                }

                ComboBox {
                    id: credBox
                    Layout.fillWidth: true
                    Material.roundedScale: theme.radius
                    textRole: "label"
                    valueRole: "id"
                    model: {
                        const items = [{ id: "", label: qsTr("None (inherit from parent / workspace)") }]
                        for (let i = 0; i < backend.allCredentials.length; ++i) {
                            const c = backend.allCredentials[i]
                            items.push({ id: c.id, label: c.name + " (" + c.summary + ")" })
                        }
                        return items
                    }
                    onActivated: dlg.selectedCredId = currentValue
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
                id: grpCancelBtn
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
                    text: grpCancelBtn.text
                    font.pixelSize: theme.fontPx(12)
                    color: theme.foreground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            Button {
                id: grpSaveBtn
                objectName: "groupSaveButton"
                text: dlg.renaming ? qsTr("Save") : qsTr("Create")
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
                    opacity: !grpSaveBtn.enabled ? 0.45 : (grpSaveBtn.down ? 0.84 : (grpSaveBtn.hovered ? 0.92 : 1.0))
                }
                contentItem: Label {
                    text: grpSaveBtn.text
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
