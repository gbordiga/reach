import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: hostsPane
    required property var presentation
    required property Item dragProxy
    signal groupMenuRequested(string path, int count, Item anchor, real x, real y)
    signal newHostRequested(string group)
    signal newGroupRequested(string group)
    signal importRequested()

    Connections {
        target: backend
        function onSelectionChanged() {
            const rows = backend.hostRows
            for (let i = 0; i < rows.length; ++i) {
                if (rows[i].rowType === "host" && rows[i].id === backend.selectedId) {
                    listView.positionViewAtIndex(i, ListView.Contain)
                    break
                }
            }
        }
    }

    ListView {
        id: listView
        objectName: "connectionsList"
        anchors.fill: parent
        clip: true
        spacing: 2
        cacheBuffer: 1400
        boundsBehavior: Flickable.StopAtBounds
        maximumFlickVelocity: 4500
        flickDeceleration: 3000
        model: backend.hostRows
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        WheelHandler {
            target: listView
            acceptedDevices: PointerDevice.Mouse
            onWheel: function(event) {
                if (event.pixelDelta.y !== 0)
                    return
                const steps = event.angleDelta.y / 120.0
                const minY = listView.originY
                const maxY = Math.max(minY, minY + listView.contentHeight - listView.height)
                listView.contentY = Math.max(minY, Math.min(maxY, listView.contentY - steps * 144))
                event.accepted = true
            }
        }

        delegate: Item {
            id: rowDelegate
            required property var modelData
            readonly property bool isSection: modelData.rowType === "section"
            readonly property bool selectedRow: !isSection && modelData.id === backend.selectedId
            readonly property var res: (!isSection && modelData.resolvedCredential) ? modelData.resolvedCredential : ({})
            width: ListView.view.width
            height: isSection
                ? theme.spacePx(30)
                : theme.spacePx(46)

            // Accordion section header (lazy-loaded only for section rows).
            Loader {
                anchors.fill: parent
                active: rowDelegate.isSection
                sourceComponent: Rectangle {
                    id: sectionBox
                    objectName: "sectionHeader_" + (rowDelegate.modelData.sectionKey || "")
                    anchors.fill: parent
                    anchors.topMargin: 2
                    radius: Math.min(5, theme.radius)
                    color: sectionDrop.containsDrag
                        ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)
                        : (sectionMouse.containsMouse ? presentation.hoverBg : presentation.subtleBg)
                    border.width: sectionDrop.containsDrag ? 1 : 0
                    border.color: theme.accent

                    DropArea {
                        id: sectionDrop
                        anchors.fill: parent
                        enabled: rowDelegate.modelData.sectionKind === "group"
                        onDropped: function(drop) {
                            if (drop.source === hostsPane.dragProxy && hostsPane.dragProxy.hostId !== "")
                                backend.moveConnectionToGroup(hostsPane.dragProxy.hostId, rowDelegate.modelData.groupPath || "")
                        }
                    }

                    MouseArea {
                        id: sectionMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: function(mouse) {
                            if (mouse.button === Qt.RightButton) {
                                if (rowDelegate.modelData.sectionKind === "group" && (rowDelegate.modelData.groupPath || "") !== "")
                                    hostsPane.groupMenuRequested(rowDelegate.modelData.groupPath, rowDelegate.modelData.count || 0, sectionBox, mouse.x, mouse.y)
                                return
                            }
                            backend.toggleSectionExpanded(rowDelegate.modelData.sectionKey)
                        }
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 6
                        z: 1

                        IconGlyph {
                            name: rowDelegate.modelData.expanded ? "chevron-down" : "chevron-right"
                            size: 11
                            color: presentation.mutedColor
                        }

                        IconGlyph {
                            visible: rowDelegate.modelData.sectionKind === "group"
                            name: (rowDelegate.modelData.groupDeviceType || "") !== ""
                                ? presentation.deviceIcon(rowDelegate.modelData.groupDeviceType)
                                : "folder"
                            size: 12
                            color: (rowDelegate.modelData.groupPath || "") === "" ? presentation.mutedColor : theme.accent
                        }

                        ProtocolBadge {
                            visible: rowDelegate.modelData.sectionKind === "protocol"
                            protocol: rowDelegate.modelData.protocol || "ssh"
                            compact: true
                        }

                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 24
                            text: rowDelegate.modelData.label || ""
                            font.pixelSize: theme.fontPx(11)
                            font.bold: true
                            color: theme.foreground
                            elide: Text.ElideRight
                        }

                        Rectangle {
                            implicitWidth: secCountRow.implicitWidth + 10
                            implicitHeight: 18
                            radius: Math.min(4, theme.radius)
                            color: presentation.panelColor
                            border.width: 1
                            border.color: presentation.dividerColor

                            RowLayout {
                                id: secCountRow
                                anchors.centerIn: parent
                                spacing: 4
                                Rectangle {
                                    visible: (rowDelegate.modelData.onlineCount || 0) > 0
                                    Layout.preferredWidth: 5
                                    Layout.preferredHeight: 5
                                    radius: 2.5
                                    color: presentation.okColor
                                }
                                Label {
                                    text: (!presentation.ultraCompactCenter && (rowDelegate.modelData.onlineCount || 0) > 0)
                                        ? ((rowDelegate.modelData.onlineCount || 0) + "/" + (rowDelegate.modelData.count || 0))
                                        : String(rowDelegate.modelData.count || 0)
                                    font.family: theme.monoFont
                                    font.pixelSize: theme.fontPx(10)
                                    font.bold: true
                                    color: presentation.mutedColor
                                }
                            }
                        }
                    }
                }
            }

            // Host row card (lazy-loaded only for host rows).
            Loader {
                anchors.fill: parent
                active: !rowDelegate.isSection
                sourceComponent: Rectangle {
                    id: hostRowRect
                    anchors.fill: parent
                    radius: Math.min(6, theme.radius)
                    color: rowDelegate.selectedRow
                        ? presentation.selectionColor
                        : (rowMouse.containsMouse ? presentation.hoverBg : "transparent")
                    border.width: 0

                    Rectangle {
                        visible: rowDelegate.selectedRow
                        width: 3
                        height: Math.min(22, parent.height - 14)
                        radius: Math.min(2, theme.radius)
                        color: theme.accent
                        anchors.left: parent.left
                        anchors.leftMargin: 2
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    HoverHandler { id: hostRowHover }

                    MouseArea {
                        id: rowMouse
                        cursorShape: Qt.PointingHandCursor
                        anchors.fill: parent
                        anchors.leftMargin: presentation.ultraCompactCenter ? 16 : 22
                        anchors.rightMargin: 28
                        hoverEnabled: true
                        onClicked: backend.setSelectedId(rowDelegate.modelData.id)
                        onDoubleClicked: backend.connectById(rowDelegate.modelData.id)
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: presentation.ultraCompactCenter ? 6 : 8
                        anchors.rightMargin: presentation.ultraCompactCenter ? 8 : 10
                        spacing: presentation.ultraCompactCenter ? 6 : 8
                        z: 1

                        Item {
                            Layout.alignment: Qt.AlignVCenter
                            Layout.preferredWidth: presentation.ultraCompactCenter ? 10 : 12
                            Layout.preferredHeight: 28
                            z: 2
                            IconGlyph {
                                anchors.centerIn: parent
                                name: "grip"
                                size: 11
                                color: presentation.mutedColor
                                opacity: hostRowHover.hovered ? 0.7 : 0.0
                            }
                            MouseArea {
                                anchors.fill: parent
                                preventStealing: true
                                cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                                drag.target: hostsPane.dragProxy
                                onPressed: function(mouse) {
                                    hostsPane.dragProxy.hostId = rowDelegate.modelData.id
                                    hostsPane.dragProxy.hostName = rowDelegate.modelData.name
                                    const p = mapToItem(hostsPane.dragProxy.parent, mouse.x, mouse.y)
                                    hostsPane.dragProxy.x = p.x - hostsPane.dragProxy.width / 2
                                    hostsPane.dragProxy.y = p.y - hostsPane.dragProxy.height / 2
                                    hostsPane.dragProxy.Drag.active = true
                                }
                                onReleased: {
                                    const proxy = hostsPane.dragProxy
                                    proxy.Drag.drop()
                                    proxy.Drag.active = false
                                }
                                onCanceled: hostsPane.dragProxy.Drag.active = false
                            }
                        }

                        // Fixed slot for device type icon (empty when unidentified, never guessing).
                        Item {
                            Layout.alignment: Qt.AlignVCenter
                            Layout.preferredWidth: presentation.ultraCompactCenter ? 18 : 20
                            Layout.preferredHeight: 20
                            IconGlyph {
                                anchors.centerIn: parent
                                visible: !!(rowDelegate.modelData.effectiveDeviceType)
                                name: presentation.deviceIcon(rowDelegate.modelData.effectiveDeviceType || "")
                                size: presentation.ultraCompactCenter ? 13 : 15
                                color: theme.foreground
                                opacity: rowDelegate.modelData.deviceTypeInferred ? 0.58 : 0.88
                            }
                        }

                        ColumnLayout {
                            id: hostRowCol
                            Layout.alignment: Qt.AlignVCenter
                            Layout.fillWidth: true
                            Layout.minimumWidth: 24
                            spacing: 1

                            RowLayout {
                                id: hostNameRow
                                Layout.fillWidth: true
                                spacing: 5

                                Label {
                                    id: hostNameLabel
                                    text: rowDelegate.modelData.name || ""
                                    font.pixelSize: theme.fontPx(12)
                                    font.weight: rowDelegate.selectedRow ? Font.Bold : Font.DemiBold
                                    verticalAlignment: Text.AlignVCenter
                                    elide: Text.ElideRight
                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.maximumWidth: Math.max(24, hostRowCol.width - ((missingCredIcon.visible ? 16 : 0) + (credBadgeIcon.visible ? 15 : 0)))
                                }

                                IconGlyph {
                                    id: missingCredIcon
                                    Layout.alignment: Qt.AlignVCenter
                                    visible: rowDelegate.res.sourceKind === "missing"
                                    name: "alert"
                                    size: 11
                                    color: presentation.dangerColor
                                }

                                IconGlyph {
                                    id: credBadgeIcon
                                    Layout.alignment: Qt.AlignVCenter
                                    visible: rowDelegate.res.sourceKind !== "none" && rowDelegate.res.sourceKind !== "missing"
                                    name: rowDelegate.res.hasKeyringPassword ? "lock" : "key"
                                    size: 10
                                    color: presentation.mutedColor
                                }

                                Item { Layout.fillWidth: true }
                            }

                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 24
                                text: rowDelegate.modelData.displayTarget || ""
                                font.family: theme.monoFont
                                font.pixelSize: theme.fontPx(10)
                                verticalAlignment: Text.AlignVCenter
                                color: presentation.mutedColor
                                elide: Text.ElideRight
                            }
                        }

                        Label {
                            Layout.alignment: Qt.AlignVCenter
                            Layout.maximumWidth: 130
                            visible: !presentation.compactCenter && (rowDelegate.modelData.group || "") !== "" && backend.groupFilter !== rowDelegate.modelData.group && backend.sortMode !== "group"
                            text: rowDelegate.modelData.group || ""
                            font.pixelSize: theme.fontPx(10)
                            verticalAlignment: Text.AlignVCenter
                            horizontalAlignment: Text.AlignRight
                            color: Qt.rgba(presentation.mutedColor.r, presentation.mutedColor.g, presentation.mutedColor.b, 0.78)
                            elide: Text.ElideLeft
                        }

                        // Status indicator slot: empty when unchecked; dot for online/checking, wifi-off for offline.
                        Item {
                            Layout.alignment: Qt.AlignVCenter
                            Layout.preferredWidth: 16
                            Layout.preferredHeight: 16

                            Rectangle {
                                objectName: "statusPill_" + (rowDelegate.modelData.id || "")
                                anchors.fill: parent
                                visible: rowDelegate.modelData.probeState === "online"
                                    || rowDelegate.modelData.probeState === "offline"
                                    || rowDelegate.modelData.probeState === "checking"
                                radius: 8
                                color: rowDelegate.modelData.probeState === "online"
                                    ? Qt.rgba(presentation.okColor.r, presentation.okColor.g, presentation.okColor.b, 0.2)
                                    : (rowDelegate.modelData.probeState === "offline"
                                       ? Qt.rgba(presentation.dangerColor.r, presentation.dangerColor.g, presentation.dangerColor.b, 0.16)
                                       : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16))

                                Rectangle {
                                    visible: rowDelegate.modelData.probeState === "online" || rowDelegate.modelData.probeState === "checking"
                                    anchors.centerIn: parent
                                    width: 6
                                    height: 6
                                    radius: 3
                                    color: presentation.probeColor(rowDelegate.modelData.probeState)
                                }

                                IconGlyph {
                                    visible: rowDelegate.modelData.probeState === "offline"
                                    anchors.centerIn: parent
                                    name: "wifi-off"
                                    size: 10
                                    color: presentation.dangerColor
                                }

                                HoverHandler { id: statusDotHover }
                                ToolTip.visible: statusDotHover.hovered
                                ToolTip.text: presentation.probeLabel(rowDelegate.modelData)
                            }
                        }

                        ProtocolBadge {
                            Layout.alignment: Qt.AlignVCenter
                            Layout.preferredWidth: theme.spacePx(44)
                            protocol: rowDelegate.modelData.protocol || "ssh"
                            compact: true
                        }

                        Item {
                            Layout.alignment: Qt.AlignVCenter
                            Layout.preferredWidth: 20
                            Layout.preferredHeight: 20
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Toggle favorite")
                            IconGlyph {
                                anchors.centerIn: parent
                                name: rowDelegate.modelData.favorite ? "star-filled" : "star"
                                size: 13
                                color: rowDelegate.modelData.favorite ? theme.accent : presentation.mutedColor
                                opacity: rowDelegate.modelData.favorite ? 1.0 : (hostRowHover.hovered ? 0.55 : 0.22)
                            }
                            MouseArea {
                                cursorShape: Qt.PointingHandCursor
                                anchors.fill: parent
                                onClicked: backend.toggleFavorite(rowDelegate.modelData.id)
                            }
                        }
                    }
                }
            }
        }
    }

    // Empty state.
    ColumnLayout {
        id: emptyStateCol
        anchors.centerIn: parent
        visible: backend.filteredCount === 0
        spacing: 12
        width: Math.min(360, parent.width - 32)
        readonly property bool emptyFolder: backend.totalCount > 0 && presentation.isSpecificGroup
            && backend.searchQuery === "" && backend.protocolFilter === "all"
            && backend.deviceTypeFilter === "all"

        IconGlyph {
            Layout.alignment: Qt.AlignHCenter
            name: emptyStateCol.emptyFolder ? "folder" : "server"
            size: 30
            color: presentation.mutedColor
            strokeWidth: 1.5
        }

        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: backend.totalCount === 0
                ? qsTr("No hosts in this workspace")
                : (emptyStateCol.emptyFolder ? qsTr("This folder is empty") : qsTr("No matching hosts"))
            font.pixelSize: theme.fontPx(15)
            font.bold: true
        }

        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: presentation.mutedColor
            font.pixelSize: theme.fontPx(12)
            text: backend.totalCount === 0
                ? qsTr("Add your first host or import an Uplink JSON workspace, OpenSSH config, or optional Royal TS XML file.")
                : (emptyStateCol.emptyFolder
                   ? qsTr("Add a host here, drag hosts from another view, or create a subfolder.")
                   : qsTr("Try clearing your search or protocol filter."))
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 8

            Button {
                id: emptyNewBtn
                visible: backend.totalCount === 0 || emptyStateCol.emptyFolder
                text: qsTr("New host")
                implicitHeight: 38
                topInset: 0
                bottomInset: 0
                verticalPadding: 0
                leftPadding: 18
                rightPadding: 18
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: hostsPane.newHostRequested(backend.groupFilter)
                background: Rectangle {
                    color: theme.accent
                    radius: Math.min(6, theme.radius)
                    opacity: emptyNewBtn.down ? 0.84 : (emptyNewBtn.hovered ? 0.92 : 1.0)
                }
                contentItem: Label {
                    text: emptyNewBtn.text
                    font.pixelSize: theme.fontPx(12)
                    font.bold: true
                    color: theme.accentForeground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Button {
                visible: emptyStateCol.emptyFolder
                text: qsTr("New subfolder")
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: hostsPane.newGroupRequested(backend.groupFilter)
            }
            Button {
                visible: backend.totalCount === 0
                text: qsTr("Import…")
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: hostsPane.importRequested()
            }
            Button {
                visible: backend.totalCount > 0 && !emptyStateCol.emptyFolder
                text: qsTr("Reset filters")
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: backend.clearFilters()
            }
        }
    }
}
