import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Popup {
    id: workspacePopup
    objectName: "workspacePopup"
    required property var presentation
    required property Item anchorItem
    signal editRequested(var workspace)
    signal removeRequested(var workspace, bool linked)
    signal createRequested()
    signal importRequested()
    signal exportRequested()
    x: presentation.rightToLeft ? (presentation.width - width - 12) : 12
    y: 92
    width: Math.min(348, presentation.width - 24)
    modal: true
    Overlay.modal: Rectangle { color: "transparent" }
    focus: true
    padding: 0
    onAboutToShow: {
        if (anchorItem.visible)
            y = anchorItem.mapToItem(parent, 0, anchorItem.height).y + 6
    }
    background: Rectangle {
        color: theme.background
        border.color: presentation.borderColor
        border.width: 1
        radius: Math.min(8, theme.radius + 2)
    }

    component PopupActionRow: Rectangle {
        id: actionRow
        property string iconName: ""
        property color iconColor: theme.foreground
        property string labelText: ""
        property color labelColor: theme.foreground
        property bool boldLabel: false
        property string shortcutHint: ""
        signal triggered()

        Layout.fillWidth: true
        Layout.leftMargin: 6
        Layout.rightMargin: 6
        implicitHeight: theme.spacePx(34)
        radius: Math.min(5, theme.radius)
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: actionRow.labelText
        Keys.onReturnPressed: function(ev) { ev.accepted = true; actionRow.triggered() }
        Keys.onSpacePressed: function(ev) { ev.accepted = true; actionRow.triggered() }
        border.width: actionRow.activeFocus ? 1.5 : 0
        border.color: theme.accent
        color: actMouse.pressed
            ? presentation.pressedBg
            : (actMouse.containsMouse ? presentation.hoverBg : "transparent")

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 10

            Item {
                Layout.preferredWidth: 14
                Layout.preferredHeight: 14
                Layout.alignment: Qt.AlignVCenter

                IconGlyph {
                    anchors.centerIn: parent
                    name: actionRow.iconName
                    size: 13
                    color: actionRow.iconColor
                }
            }

            Label {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                text: actionRow.labelText
                font.pixelSize: theme.fontPx(12)
                font.bold: actionRow.boldLabel
                color: actionRow.labelColor
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }

            Label {
                visible: actionRow.shortcutHint !== ""
                Layout.alignment: Qt.AlignVCenter
                text: actionRow.shortcutHint
                font.family: theme.monoFont
                font.pixelSize: theme.fontPx(10)
                color: presentation.mutedColor
                opacity: 0.75
            }
        }

        MouseArea {
            id: actMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: actionRow.triggered()
        }
    }

    contentItem: ColumnLayout {
        width: workspacePopup.availableWidth
        spacing: 2
        LayoutMirroring.enabled: presentation.rightToLeft
        LayoutMirroring.childrenInherit: true

        // Zone 1: workspace switcher list.
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.topMargin: 10
            Layout.bottomMargin: 4
            spacing: 6

            Label {
                Layout.fillWidth: true
                text: qsTr("WORKSPACES")
                font.pixelSize: theme.fontPx(10)
                font.bold: true
                font.letterSpacing: 0.9
                color: presentation.mutedColor
            }

            Label {
                text: String(backend.workspaces.length)
                font.family: theme.monoFont
                font.pixelSize: theme.fontPx(10)
                color: presentation.mutedColor
                opacity: 0.75
            }
        }

        Flickable {
            id: wsListFlick
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(wsListCol.implicitHeight, theme.spacePx(264))
            contentHeight: wsListCol.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {
                policy: wsListCol.implicitHeight > theme.spacePx(264) ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
            }

            ColumnLayout {
                id: wsListCol
                width: wsListFlick.width
                spacing: 2

                Repeater {
                    model: backend.workspaces
                    delegate: Rectangle {
                        id: wsRow
                    objectName: "workspaceRow_" + modelData.id
                        required property var modelData
                        readonly property bool active: !!modelData.isActive
                        readonly property bool isLinked: !!modelData.linked
                        readonly property bool isMissing: !!modelData.missing
                        readonly property bool isRo: !!modelData.readOnly
                        readonly property color dotColor: presentation.wsColorHex(modelData.color)

                        Layout.fillWidth: true
                        Layout.leftMargin: 6
                        Layout.rightMargin: 6
                        implicitHeight: theme.spacePx(48)
                        radius: Math.min(6, theme.radius)
                        activeFocusOnTab: true
                        Accessible.role: Accessible.Button
                        Accessible.name: wsRow.modelData.name
                        Keys.onReturnPressed: function(ev) {
                            ev.accepted = true
                            const id = wsRow.modelData.id
                            workspacePopup.close()
                            backend.switchWorkspace(id)
                        }
                        Keys.onSpacePressed: function(ev) {
                            ev.accepted = true
                            const id = wsRow.modelData.id
                            workspacePopup.close()
                            backend.switchWorkspace(id)
                        }
                        color: active
                            ? presentation.selectionColor
                            : (wpMouse.pressed ? presentation.pressedBg : (wpMouse.containsMouse ? presentation.hoverBg : "transparent"))
                        border.width: wsRow.activeFocus ? 1.5 : (active ? 1 : 0)
                        border.color: wsRow.activeFocus ? theme.accent : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.30)

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 10

                            // Fixed 14px dot slot so labels align cleanly with action icons below.
                            Item {
                                Layout.preferredWidth: 14
                                Layout.preferredHeight: 14
                                Layout.alignment: Qt.AlignVCenter

                                Rectangle {
                                    anchors.centerIn: parent
                                    width: wsRow.active ? 14 : 0
                                    height: width
                                    radius: width / 2
                                    color: "transparent"
                                    border.width: 1
                                    border.color: Qt.rgba(wsRow.dotColor.r, wsRow.dotColor.g, wsRow.dotColor.b, 0.45)
                                    visible: wsRow.active
                                }

                                Rectangle {
                                    anchors.centerIn: parent
                                    width: wsRow.active ? 8 : 9
                                    height: width
                                    radius: width / 2
                                    color: wsRow.dotColor
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignVCenter
                                spacing: 2

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6

                                    Label {
                                        Layout.fillWidth: true
                                        Layout.alignment: Qt.AlignVCenter
                                        text: wsRow.modelData.name
                                        font.pixelSize: theme.fontPx(12)
                                        font.bold: wsRow.active
                                        color: theme.foreground
                                        elide: Text.ElideRight
                                    }

                                    Rectangle {
                                        visible: wsRow.isMissing || wsRow.isRo
                                        Layout.alignment: Qt.AlignVCenter
                                        implicitWidth: wsBadgeLabel.implicitWidth + 10
                                        implicitHeight: 16
                                        radius: 4
                                        color: wsRow.isMissing
                                            ? Qt.rgba(presentation.warnColor.r, presentation.warnColor.g, presentation.warnColor.b, 0.16)
                                            : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                                        border.width: 1
                                        border.color: wsRow.isMissing
                                            ? Qt.rgba(presentation.warnColor.r, presentation.warnColor.g, presentation.warnColor.b, 0.40)
                                            : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.14)

                                        Label {
                                            id: wsBadgeLabel
                                            anchors.centerIn: parent
                                            text: wsRow.isMissing ? qsTr("Missing") : qsTr("RO")
                                            font.pixelSize: theme.fontPx(10)
                                            font.bold: true
                                            color: wsRow.isMissing ? presentation.warnColor : presentation.mutedColor
                                        }
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 5

                                    Label {
                                        Layout.alignment: Qt.AlignVCenter
                                        text: wsRow.isMissing
                                            ? qsTr("Unavailable")
                                            : qsTr("%Ln hosts", "", wsRow.modelData.hostCount)
                                        font.pixelSize: theme.fontPx(10)
                                        color: wsRow.isMissing ? presentation.warnColor : presentation.mutedColor
                                    }

                                    Label {
                                        visible: !wsRow.isMissing
                                        Layout.alignment: Qt.AlignVCenter
                                        text: "·"
                                        font.pixelSize: theme.fontPx(10)
                                        color: presentation.mutedColor
                                        opacity: 0.7
                                    }

                                    IconGlyph {
                                        visible: wsRow.isLinked && !wsRow.isMissing
                                        Layout.alignment: Qt.AlignVCenter
                                        name: "link"
                                        size: 10
                                        color: presentation.mutedColor
                                    }

                                    Label {
                                        visible: !wsRow.isMissing
                                        Layout.fillWidth: true
                                        Layout.alignment: Qt.AlignVCenter
                                        text: wsRow.isLinked
                                            ? (wsRow.modelData.parentFolder || qsTr("External file"))
                                            : qsTr("Local")
                                        font.pixelSize: theme.fontPx(10)
                                        color: presentation.mutedColor
                                        elide: Text.ElideMiddle
                                    }
                                }
                            }

                            Item {
                                Layout.preferredWidth: 16
                                Layout.preferredHeight: 16
                                Layout.alignment: Qt.AlignVCenter

                                IconGlyph {
                                    anchors.centerIn: parent
                                    visible: wsRow.active
                                    name: "check"
                                    size: 13
                                    color: theme.accent
                                }
                            }
                        }

                        MouseArea {
                            id: wpMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                const id = wsRow.modelData.id
                                workspacePopup.close()
                                backend.switchWorkspace(id)
                            }
                        }
                    }
                }
            }
        }

        // Zone 2: actions strictly scoped to the active workspace.
        Rectangle {
            Layout.fillWidth: true
            Layout.topMargin: 6
            Layout.preferredHeight: 1
            color: presentation.dividerColor
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.topMargin: 8
            Layout.bottomMargin: 3
            spacing: 6

            Rectangle {
                Layout.preferredWidth: 6
                Layout.preferredHeight: 6
                Layout.alignment: Qt.AlignVCenter
                radius: 3
                color: presentation.wsColorHex(backend.activeWorkspace.color || "blue")
            }

            Label {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("ACTIVE · %1").arg(backend.activeWorkspace.name || "")
                font.pixelSize: theme.fontPx(10)
                font.bold: true
                font.letterSpacing: 0.7
                color: presentation.mutedColor
                elide: Text.ElideRight
            }
        }

        PopupActionRow {
            iconName: "settings"
            labelText: qsTr("Properties…")
            onTriggered: {
                workspacePopup.close()
                workspacePopup.editRequested(backend.activeWorkspace)
            }
        }

        PopupActionRow {
            iconName: "upload"
            iconColor: presentation.mutedColor
            labelText: qsTr("Export…")
            shortcutHint: "Ctrl+Shift+E"
            onTriggered: {
                workspacePopup.close()
                workspacePopup.exportRequested()
            }
        }

        PopupActionRow {
            visible: backend.workspaces.length > 1
            iconName: backend.activeWorkspaceLinked ? "x" : "trash"
            iconColor: backend.activeWorkspaceLinked ? presentation.mutedColor : presentation.dangerColor
            labelText: backend.activeWorkspaceLinked ? qsTr("Remove from list") : qsTr("Delete…")
            labelColor: backend.activeWorkspaceLinked ? theme.foreground : presentation.dangerColor
            onTriggered: {
                workspacePopup.close()
                workspacePopup.removeRequested(backend.activeWorkspace, backend.activeWorkspaceLinked)
            }
        }

        // Zone 3: global workspace actions.
        Rectangle {
            Layout.fillWidth: true
            Layout.topMargin: 6
            Layout.bottomMargin: 4
            Layout.preferredHeight: 1
            color: presentation.dividerColor
        }

        PopupActionRow {
            iconName: "plus"
            iconColor: theme.accent
            labelText: qsTr("New workspace…")
            onTriggered: {
                workspacePopup.close()
                workspacePopup.createRequested()
            }
        }

        PopupActionRow {
            iconName: "folder"
            iconColor: presentation.mutedColor
            labelText: qsTr("Open workspace…")
            onTriggered: {
                workspacePopup.close()
                backend.openLinkWorkspacePicker()
            }
        }

        PopupActionRow {
            Layout.bottomMargin: 6
            iconName: "download"
            iconColor: presentation.mutedColor
            labelText: qsTr("Import…")
            shortcutHint: "I"
            onTriggered: {
                workspacePopup.close()
                workspacePopup.importRequested()
            }
        }
    }
}
