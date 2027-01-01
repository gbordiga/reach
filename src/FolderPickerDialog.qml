import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "folderPickerDialog"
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

    // Modes: "host" | "hosts" | "group" | "select"
    property string mode: "host"
    property string targetId: ""
    property var targetIds: []
    property string targetName: ""
    property string currentPath: ""
    property string selectedPath: ""
    property bool creatingInline: false
    property var folderModel: []

    signal folderPicked(string path)

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color borderColor: theme.colors.selection || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.16)
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.68 : 0.66)
    readonly property color subtleBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.05 : 0.06)

    title: mode === "group"
        ? qsTr("Move folder")
        : (mode === "select" ? qsTr("Select folder") : qsTr("Move to folder"))

    function rebuildModel() {
        const items = [{
            path: "",
            label: dlg.mode === "group" ? qsTr("Top level") : qsTr("Ungrouped"),
            depth: 0,
            hasCred: false,
            deviceType: ""
        }]
        for (let i = 0; i < backend.groups.length; ++i) {
            const g = backend.groups[i]
            if (dlg.mode === "group") {
                if (g.path === dlg.targetId || g.path.startsWith(dlg.targetId + " / "))
                    continue
            }
            items.push({
                path: g.path,
                label: g.label,
                depth: g.depth + 1,
                hasCred: (g.defaultCredentialId || "") !== "",
                deviceType: g.effectiveDeviceType || ""
            })
        }
        folderModel = items
    }

    function openForHost(hostId, hostName, curGroup) {
        mode = "host"
        targetId = hostId || ""
        targetIds = []
        targetName = hostName || ""
        currentPath = curGroup || ""
        selectedPath = currentPath
        creatingInline = false
        inlineFolderField.text = ""
        rebuildModel()
        open()
    }

    function openForHosts(hostIds) {
        mode = "hosts"
        targetId = ""
        targetIds = hostIds || []
        targetName = qsTr("%Ln hosts selected", "", targetIds.length)
        currentPath = ""
        selectedPath = ""
        creatingInline = false
        inlineFolderField.text = ""
        rebuildModel()
        open()
    }

    function openForGroup(sourcePath) {
        mode = "group"
        targetId = sourcePath || ""
        targetName = sourcePath || ""
        const parts = targetId.split(" / ")
        currentPath = parts.length > 1 ? parts.slice(0, parts.length - 1).join(" / ") : ""
        selectedPath = currentPath
        creatingInline = false
        inlineFolderField.text = ""
        rebuildModel()
        open()
    }

    function openForSelect(curGroup) {
        mode = "select"
        targetId = ""
        targetName = ""
        currentPath = curGroup || ""
        selectedPath = currentPath
        creatingInline = false
        inlineFolderField.text = ""
        rebuildModel()
        open()
    }

    function createInlineFolder() {
        const name = inlineFolderField.text.trim()
        if (name === "") {
            inlineFolderField.forceActiveFocus()
            return
        }
        const created = backend.createGroup(selectedPath, name)
        if (created !== "") {
            inlineFolderField.text = ""
            creatingInline = false
            rebuildModel()
            selectedPath = created
        }
    }

    function applyChoice(path) {
        selectedPath = path
        if (mode === "host")
            backend.moveConnectionToGroup(targetId, selectedPath)
        else if (mode === "hosts")
            backend.moveConnectionsToGroup(targetIds, selectedPath)
        else if (mode === "group")
            backend.moveGroup(targetId, selectedPath)
        else
            folderPicked(selectedPath)
        close()
    }

    contentItem: Item {
        implicitWidth: 420
        implicitHeight: pickerCol.implicitHeight + 6
        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            id: pickerCol
            anchors.left: parent.left
            anchors.right: parent.right
            y: 2
            spacing: 10

            Label {
                Layout.fillWidth: true
                visible: dlg.targetName !== ""
                text: dlg.targetName
                font.pixelSize: theme.fontPx(12)
                color: dlg.mutedColor
                elide: Text.ElideRight
            }

            Rectangle {
                Layout.fillWidth: true
                readonly property real maxListH: Overlay.overlay ? Math.max(160, Overlay.overlay.height - 290) : 260
                Layout.preferredHeight: Math.min(maxListH, Math.max(120, folderList.contentHeight + 12))
                radius: Math.min(6, theme.radius)
                color: dlg.subtleBg
                border.width: 1
                border.color: dlg.borderColor

                ListView {
                    id: folderList
                    objectName: "folderPickerList"
                    anchors.fill: parent
                    anchors.margins: 6
                    clip: true
                    spacing: 2
                    model: dlg.folderModel
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool chosen: dlg.selectedPath === modelData.path
                        width: ListView.view.width
                        height: 34
                        radius: Math.min(4, theme.radius)
                        color: chosen
                            ? theme.colors.selection
                            : (fMouse.containsMouse ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.06) : "transparent")

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8 + modelData.depth * 14
                            anchors.rightMargin: 8
                            spacing: 7

                            IconGlyph {
                                name: modelData.path === ""
                                    ? "grid"
                                    : (modelData.deviceType !== "" ? win.deviceIcon(modelData.deviceType) : "folder")
                                size: 13
                                color: chosen ? theme.accent : dlg.mutedColor
                            }

                            Label {
                                Layout.fillWidth: true
                                text: modelData.label
                                font.pixelSize: theme.fontPx(12)
                                font.bold: chosen
                                elide: Text.ElideRight
                            }

                            IconGlyph {
                                visible: modelData.hasCred
                                name: "key"
                                size: 11
                                color: theme.accent
                            }

                            IconGlyph {
                                visible: chosen
                                name: "check"
                                size: 13
                                color: theme.accent
                            }
                        }

                        MouseArea {
                            id: fMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: dlg.selectedPath = modelData.path
                            onDoubleClicked: dlg.applyChoice(modelData.path)
                        }
                    }
                }
            }

            // Inline new folder creator nested under currently highlighted folder.
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                visible: dlg.creatingInline

                TextField {
                    id: inlineFolderField
                    objectName: "inlineFolderField"
                    Layout.fillWidth: true
                    placeholderText: dlg.selectedPath !== ""
                        ? qsTr("Subfolder under \"%1\"").arg(dlg.selectedPath)
                        : qsTr("New top-level folder")
                    onAccepted: dlg.createInlineFolder()
                }

                Button {
                    id: addInlineBtn
                    text: qsTr("Add")
                    implicitHeight: 36
                    topInset: 0
                    bottomInset: 0
                    leftPadding: 14
                    rightPadding: 14
                    Material.roundedScale: theme.radius
                    onClicked: dlg.createInlineFolder()
                    background: Rectangle {
                        color: theme.accent
                        radius: Math.min(6, theme.radius)
                        opacity: addInlineBtn.down ? 0.84 : (addInlineBtn.hovered ? 0.92 : 1.0)
                    }
                    contentItem: Label {
                        text: addInlineBtn.text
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

    footer: Control {
        leftPadding: 22
        rightPadding: 22
        topPadding: 10
        bottomPadding: 18
        contentItem: RowLayout {
            spacing: 8
            LayoutMirroring.enabled: dlg.rightToLeft
            LayoutMirroring.childrenInherit: true

            Button {
                id: newSubBtn
                flat: true
                implicitHeight: 36
                topInset: 0
                bottomInset: 0
                leftPadding: 10
                rightPadding: 10
                Material.roundedScale: theme.radius
                onClicked: {
                    dlg.creatingInline = !dlg.creatingInline
                    if (dlg.creatingInline)
                        inlineFolderField.forceActiveFocus()
                }
                contentItem: RowLayout {
                    spacing: 6
                    IconGlyph { name: "folder-plus"; size: 13; color: theme.accent }
                    Label { text: qsTr("New folder"); font.pixelSize: theme.fontPx(12); color: theme.foreground }
                }
            }

            Item { Layout.fillWidth: true }

            Button {
                id: fpCancelBtn
                text: qsTr("Cancel")
                flat: true
                implicitHeight: 36
                topInset: 0
                bottomInset: 0
                verticalPadding: 0
                leftPadding: 14
                rightPadding: 14
                Material.roundedScale: theme.radius
                onClicked: dlg.close()
                contentItem: Label {
                    text: fpCancelBtn.text
                    font.pixelSize: theme.fontPx(12)
                    color: theme.foreground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            Button {
                id: fpApplyBtn
                objectName: "folderPickerApplyButton"
                text: dlg.mode === "select" ? qsTr("Select") : qsTr("Move")
                implicitHeight: 36
                topInset: 0
                bottomInset: 0
                verticalPadding: 0
                leftPadding: 18
                rightPadding: 18
                Material.roundedScale: theme.radius
                onClicked: dlg.applyChoice(dlg.selectedPath)
                background: Rectangle {
                    color: theme.accent
                    radius: Math.min(6, theme.radius)
                    opacity: fpApplyBtn.down ? 0.84 : (fpApplyBtn.hovered ? 0.92 : 1.0)
                }
                contentItem: Label {
                    text: fpApplyBtn.text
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
