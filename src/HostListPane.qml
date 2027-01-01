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
    signal editHostRequested(var host)
    signal moveHostRequested(var host)
    signal moveHostsRequested(var hostIds)
    signal deleteHostRequested(var host)
    signal deleteHostsRequested(var hostIds)

    readonly property bool menuOpen: hostContextMenu.opened || deviceTypeMenu.opened
    function closeMenu() {
        deviceTypeMenu.close()
        hostContextMenu.close()
    }

    property var selectedIds: ({})
    property int selectedCount: 0
    property string selectionAnchorId: ""
    readonly property bool hasMultiSelection: selectedCount > 1

    function isMultiSelected(id) {
        return !!selectedIds[id]
    }

    function clearMultiSelect() {
        selectedIds = ({})
        selectedCount = 0
        selectionAnchorId = ""
    }

    function _syncSelectedCount(map) {
        selectedIds = map
        selectedCount = Object.keys(map).length
    }

    function toggleMultiSelect(id) {
        const next = Object.assign({}, selectedIds)
        if (selectedCount === 0 && backend.selectedId && backend.selectedId !== id)
            next[backend.selectedId] = true
        if (next[id])
            delete next[id]
        else
            next[id] = true
        _syncSelectedCount(next)
        selectionAnchorId = id
        backend.setSelectedId(id)
    }

    function rangeSelectTo(id) {
        const anchor = selectionAnchorId || backend.selectedId
        const rows = backend.hostRows
        let start = -1
        let end = -1
        for (let i = 0; i < rows.length; ++i) {
            if (rows[i].rowType !== "host")
                continue
            if (rows[i].id === anchor) start = i
            if (rows[i].id === id) end = i
        }
        if (start < 0 || end < 0) {
            toggleMultiSelect(id)
            return
        }
        const lo = Math.min(start, end)
        const hi = Math.max(start, end)
        const next = ({})
        for (let i = lo; i <= hi; ++i) {
            if (rows[i].rowType === "host")
                next[rows[i].id] = true
        }
        _syncSelectedCount(next)
        backend.setSelectedId(id)
    }

    function selectAllVisibleHosts() {
        const rows = backend.hostRows
        const next = ({})
        for (let i = 0; i < rows.length; ++i) {
            if (rows[i].rowType === "host")
                next[rows[i].id] = true
        }
        _syncSelectedCount(next)
    }

    function currentTargetIds(clickedId) {
        if (selectedCount > 1 && selectedIds[clickedId])
            return Object.keys(selectedIds)
        return clickedId ? [clickedId] : []
    }

    property var menuHost: null
    property var menuHostIds: []
    property var deviceTypeTargetIds: []
    property string deviceTypeCurrentKey: ""
    readonly property var deviceTypeOptions: [
        { key: "auto", label: qsTr("Device type: Auto"), icon: "grid" },
        { key: "server", label: qsTr("Server"), icon: "server" },
        { key: "pc", label: qsTr("PC / Workstation"), icon: "monitor" },
        { key: "laptop", label: qsTr("Laptop"), icon: "laptop" },
        { key: "network", label: qsTr("Network"), icon: "network" },
        { key: "router", label: qsTr("Router"), icon: "router" },
        { key: "switch", label: qsTr("Switch"), icon: "switch" },
        { key: "firewall", label: qsTr("Firewall"), icon: "shield" },
        { key: "ap", label: qsTr("Access Point"), icon: "wifi" },
        { key: "hypervisor", label: qsTr("Hypervisor"), icon: "cpu" },
        { key: "container", label: qsTr("Container"), icon: "box" },
        { key: "database", label: qsTr("Database"), icon: "database" },
        { key: "storage", label: qsTr("Storage / NAS"), icon: "hard-drive" },
        { key: "printer", label: qsTr("Printer"), icon: "printer" },
        { key: "camera", label: qsTr("Camera / NVR"), icon: "video" },
        { key: "ups", label: qsTr("UPS / Power"), icon: "zap" },
        { key: "industrial", label: qsTr("Industrial / PLC"), icon: "factory" },
        { key: "cloud", label: qsTr("Cloud"), icon: "cloud" }
    ]

    function clampMenuY(preferredY, menuH) {
        const maxY = Math.max(8, hostsPane.height - menuH - 8)
        return Math.max(8, Math.min(maxY, preferredY))
    }

    function openHostMenu(host, anchorItem, mx, my) {
        if (!host || !host.id)
            return
        menuHost = host
        const ids = currentTargetIds(host.id)
        menuHostIds = ids
        if (ids.length <= 1) {
            clearMultiSelect()
            backend.setSelectedId(host.id)
        }
        const mapped = anchorItem ? anchorItem.mapToItem(hostsPane, mx, my) : Qt.point(mx, my)
        const menuW = 224
        const maxX = Math.max(8, hostsPane.width - menuW - 8)
        let menuH = 190 // multi: header + 4 rows + 2 separators + padding
        if (ids.length <= 1) {
            menuH = 264
            if (host.protocol === "rdp") menuH += 34
            if (host.resolvedCredential && host.resolvedCredential.credentialId) menuH += 34
        }
        hostContextMenu.x = Math.max(8, Math.min(maxX, mapped.x))
        hostContextMenu.y = clampMenuY(mapped.y, menuH)
        hostContextMenu.open()
    }

    function openDeviceTypeMenu(anchorItem, ids, currentKey) {
        if (!ids || ids.length === 0)
            return
        deviceTypeTargetIds = ids.slice()
        deviceTypeCurrentKey = currentKey || ""
        const menuW = deviceTypeMenu.width
        const maxH = Math.min(360, Math.max(120, hostsPane.height - 16))
        const contentH = hostsPane.deviceTypeOptions.length * 30 + 8
        const menuH = Math.min(maxH, contentH)
        const anchorPt = anchorItem ? anchorItem.mapToItem(hostsPane, 0, 0) : Qt.point(hostContextMenu.x, hostContextMenu.y)
        const openRightX = anchorPt.x + (anchorItem ? anchorItem.width : 0) + 4
        const fitsRight = openRightX + menuW <= hostsPane.width - 8
        const rawX = fitsRight ? openRightX : Math.max(8, anchorPt.x - menuW - 4)
        deviceTypeMenu.x = Math.max(8, Math.min(Math.max(8, hostsPane.width - menuW - 8), rawX))
        deviceTypeMenu.y = clampMenuY(anchorPt.y - 4, menuH)
        deviceTypeMenu.maxListHeight = maxH - 8
        deviceTypeMenu.open()
    }

    Menu {
        id: hostContextMenu
        objectName: "hostMoreMenu"
        width: 224
        leftPadding: 0
        rightPadding: 0
        topPadding: 4
        bottomPadding: 4
        modal: true
        Overlay.modal: Rectangle { color: "transparent" }
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: presentation.panelColor
            border.color: presentation.borderColor
            border.width: 1
            radius: Math.min(8, theme.radius)
        }

        readonly property var h: hostsPane.menuHost || ({})
        readonly property var ids: hostsPane.menuHostIds || []
        readonly property bool isMulti: ids.length > 1
        readonly property var res: (h && h.resolvedCredential) ? h.resolvedCredential : ({})

        MenuItem {
            visible: hostContextMenu.isMulti
            enabled: false
            height: visible ? 28 : 0
            contentItem: Label {
                text: qsTr("%Ln hosts selected", "", hostContextMenu.ids.length)
                font.pixelSize: theme.fontPx(10.5)
                font.bold: true
                color: presentation.mutedColor
                verticalAlignment: Text.AlignVCenter
            }
        }

        MenuItem {
            visible: !hostContextMenu.isMulti
            text: qsTr("Connect")
            height: visible ? 34 : 0
            onTriggered: if (hostContextMenu.h.id) backend.connectById(hostContextMenu.h.id)
            contentItem: RowLayout {
                spacing: 8
                IconGlyph { name: "play"; size: 13; color: theme.accent }
                Label { Layout.fillWidth: true; text: parent.parent.text; font.pixelSize: theme.fontPx(12); font.weight: Font.Medium; color: theme.foreground }
            }
        }

        MenuItem {
            visible: !hostContextMenu.isMulti && hostContextMenu.h.protocol === "rdp"
            height: visible ? 34 : 0
            text: qsTr("Connect as…")
            onTriggered: if (hostContextMenu.h.id) backend.connectRdpPrompted(hostContextMenu.h.id)
            contentItem: RowLayout {
                spacing: 8
                IconGlyph { name: "user"; size: 13; color: presentation.mutedColor }
                Label { Layout.fillWidth: true; text: parent.parent.text; font.pixelSize: theme.fontPx(12); color: theme.foreground }
            }
        }

        MenuItem {
            text: hostContextMenu.isMulti ? qsTr("Check selected") : qsTr("Check")
            height: 34
            onTriggered: {
                if (hostContextMenu.ids.length > 0)
                    backend.probeConnections(hostContextMenu.ids)
            }
            contentItem: RowLayout {
                spacing: 8
                IconGlyph { name: "activity"; size: 13; color: presentation.mutedColor }
                Label { Layout.fillWidth: true; text: parent.parent.text; font.pixelSize: theme.fontPx(12); color: theme.foreground }
            }
        }

        MenuItem {
            visible: !hostContextMenu.isMulti && !!(hostContextMenu.res && hostContextMenu.res.credentialId)
            height: visible ? 34 : 0
            text: qsTr("Open credential")
            onTriggered: if (hostContextMenu.res && hostContextMenu.res.credentialId) backend.jumpToCredential(hostContextMenu.res.credentialId)
            contentItem: RowLayout {
                spacing: 8
                IconGlyph { name: "key"; size: 13; color: presentation.mutedColor }
                Label { Layout.fillWidth: true; text: parent.parent.text; font.pixelSize: theme.fontPx(12); color: theme.foreground }
            }
        }

        MenuSeparator {
            padding: 0
            topPadding: 4
            bottomPadding: 4
            contentItem: Rectangle { implicitHeight: 1; color: presentation.dividerColor }
        }

        MenuItem {
            visible: !hostContextMenu.isMulti
            text: qsTr("Edit")
            height: visible ? 34 : 0
            onTriggered: if (hostContextMenu.h.id) hostsPane.editHostRequested(hostContextMenu.h)
            contentItem: RowLayout {
                spacing: 8
                IconGlyph { name: "edit"; size: 13; color: presentation.mutedColor }
                Label { Layout.fillWidth: true; text: parent.parent.text; font.pixelSize: theme.fontPx(12); color: theme.foreground }
            }
        }

        MenuItem {
            text: qsTr("Move to folder…")
            height: 34
            onTriggered: {
                if (hostContextMenu.isMulti)
                    hostsPane.moveHostsRequested(hostContextMenu.ids)
                else if (hostContextMenu.h.id)
                    hostsPane.moveHostRequested(hostContextMenu.h)
            }
            contentItem: RowLayout {
                spacing: 8
                IconGlyph { name: "folder-move"; size: 13; color: presentation.mutedColor }
                Label { Layout.fillWidth: true; text: parent.parent.text; font.pixelSize: theme.fontPx(12); color: theme.foreground }
            }
        }

        MenuItem {
            id: setDeviceTypeItem
            objectName: "setDeviceTypeMenuItem"
            text: qsTr("Set device type")
            height: 34
            onTriggered: {
                const targetIds = hostContextMenu.ids.slice()
                const curKey = hostContextMenu.isMulti ? "" : (hostContextMenu.h.deviceType || "auto")
                hostsPane.openDeviceTypeMenu(setDeviceTypeItem, targetIds, curKey)
            }
            contentItem: RowLayout {
                spacing: 8
                IconGlyph { name: "layers"; size: 13; color: presentation.mutedColor }
                Label { Layout.fillWidth: true; text: setDeviceTypeItem.text; font.pixelSize: theme.fontPx(12); color: theme.foreground }
                IconGlyph { name: "chevron-right"; size: 12; color: presentation.mutedColor }
            }
        }

        MenuItem {
            visible: !hostContextMenu.isMulti
            text: qsTr("Duplicate")
            height: visible ? 34 : 0
            onTriggered: if (hostContextMenu.h.id) backend.duplicateConnection(hostContextMenu.h.id)
            contentItem: RowLayout {
                spacing: 8
                IconGlyph { name: "duplicate"; size: 13; color: presentation.mutedColor }
                Label { Layout.fillWidth: true; text: parent.parent.text; font.pixelSize: theme.fontPx(12); color: theme.foreground }
            }
        }

        MenuSeparator {
            padding: 0
            topPadding: 4
            bottomPadding: 4
            contentItem: Rectangle { implicitHeight: 1; color: presentation.dividerColor }
        }

        MenuItem {
            text: hostContextMenu.isMulti ? qsTr("Delete (%1)").arg(hostContextMenu.ids.length) : qsTr("Delete")
            height: 34
            onTriggered: {
                if (hostContextMenu.isMulti) {
                    hostsPane.deleteHostsRequested(hostContextMenu.ids)
                    hostsPane.clearMultiSelect()
                } else if (hostContextMenu.h.id) {
                    hostsPane.deleteHostRequested(hostContextMenu.h)
                }
            }
            contentItem: RowLayout {
                spacing: 8
                IconGlyph { name: "trash"; size: 13; color: presentation.dangerColor }
                Label { Layout.fillWidth: true; text: parent.parent.text; font.pixelSize: theme.fontPx(12); color: presentation.dangerColor }
            }
        }
    }

    Popup {
        id: deviceTypeMenu
        objectName: "deviceTypeMenu"
        property real maxListHeight: 352
        width: 216
        padding: 4
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        Overlay.modal: Rectangle { color: "transparent" }
        background: Rectangle {
            color: presentation.panelColor
            border.color: presentation.borderColor
            border.width: 1
            radius: Math.min(8, theme.radius)
        }
        contentItem: ListView {
            id: deviceTypeList
            implicitWidth: 208
            implicitHeight: Math.min(deviceTypeMenu.maxListHeight, contentHeight)
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: hostsPane.deviceTypeOptions
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            delegate: Rectangle {
                id: dtRow
                required property var modelData
                readonly property bool isCurrent: hostsPane.deviceTypeCurrentKey === modelData.key
                width: ListView.view.width
                height: 30
                radius: Math.min(5, theme.radius)
                color: dtMouse.containsMouse
                    ? presentation.hoverBg
                    : (dtRow.isCurrent ? presentation.selectionColor : "transparent")
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 8
                    IconGlyph {
                        name: dtRow.modelData.icon
                        size: 13
                        color: dtRow.isCurrent ? theme.accent : presentation.mutedColor
                    }
                    Label {
                        Layout.fillWidth: true
                        text: dtRow.modelData.label
                        font.pixelSize: theme.fontPx(12)
                        font.weight: dtRow.isCurrent ? Font.DemiBold : Font.Normal
                        color: theme.foreground
                        elide: Text.ElideRight
                    }
                    IconGlyph {
                        visible: dtRow.isCurrent
                        name: "check"
                        size: 12
                        color: theme.accent
                    }
                }
                MouseArea {
                    id: dtMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (hostsPane.deviceTypeTargetIds.length > 0)
                            backend.setConnectionsDeviceType(hostsPane.deviceTypeTargetIds, dtRow.modelData.key)
                        deviceTypeMenu.close()
                    }
                }
            }
        }
    }

    property string lastScrolledId: backend.selectedId

    Connections {
        target: backend
        function onFilterChanged() {
            hostsPane.clearMultiSelect()
        }
        function onSelectionChanged() {
            if (backend.selectedId === hostsPane.lastScrolledId)
                return
            hostsPane.lastScrolledId = backend.selectedId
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
            readonly property bool selectedRow: !isSection && (modelData.id === backend.selectedId || (hostsPane.selectedCount > 1 && hostsPane.isMultiSelected(modelData.id)))
            readonly property string deviceGroupRole: (!isSection && modelData.deviceGroupRole) ? modelData.deviceGroupRole : ""
            readonly property int deviceGroupCount: (!isSection && modelData.deviceGroupCount) ? modelData.deviceGroupCount : 1
            readonly property bool isGroupedDevice: deviceGroupRole !== ""
            readonly property bool isGroupedChild: deviceGroupRole === "middle" || deviceGroupRole === "last"
            readonly property var res: (!isSection && modelData.resolvedCredential) ? modelData.resolvedCredential : ({})
            readonly property string liveProbeState: {
                void backend.probeRevision
                return isSection ? "" : backend.probeStateFor(modelData.id || "")
            }
            readonly property int liveLatencyMs: {
                void backend.probeRevision
                return isSection ? -1 : backend.probeLatencyFor(modelData.id || "")
            }
            width: ListView.view.width
            height: isSection
                ? theme.spacePx(30)
                : (isGroupedDevice
                    ? (deviceGroupRole === "first"
                        ? theme.spacePx(49)
                        : (deviceGroupRole === "last" ? theme.spacePx(41) : theme.spacePx(38)))
                    : theme.spacePx(46))

            // Accordion section header (lazy-loaded only for section rows).
            Loader {
                anchors.fill: parent
                active: rowDelegate.isSection
                sourceComponent: Rectangle {
                    id: sectionBox
                    objectName: "sectionHeader_" + (rowDelegate.modelData.sectionKey || "")
                    readonly property int liveOnlineCount: {
                        void backend.probeRevision
                        return backend.sectionOnlineCount(rowDelegate.modelData.sectionKey || "")
                    }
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
                                    visible: sectionBox.liveOnlineCount > 0
                                    Layout.preferredWidth: 5
                                    Layout.preferredHeight: 5
                                    radius: 2.5
                                    color: presentation.okColor
                                }
                                Label {
                                    text: (!presentation.ultraCompactCenter && sectionBox.liveOnlineCount > 0)
                                        ? (sectionBox.liveOnlineCount + "/" + (rowDelegate.modelData.count || 0))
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
                sourceComponent: Item {
                    id: hostRowRect
                    anchors.fill: parent
                    readonly property real outerTop: rowDelegate.deviceGroupRole === "first" ? 3 : 0
                    readonly property real outerBottom: rowDelegate.deviceGroupRole === "last" ? 3 : 0
                    readonly property real iconCenterX: (presentation.ultraCompactCenter ? 6 : 8)
                        + (presentation.ultraCompactCenter ? 10 : 12)
                        + (presentation.ultraCompactCenter ? 6 : 8)
                        + (presentation.ultraCompactCenter ? 9 : 10)
                    readonly property string childServiceLabel: {
                        const proto = (rowDelegate.modelData.protocol || "").toLowerCase()
                        const rawPort = rowDelegate.modelData.port || 0
                        const tls = !!rowDelegate.modelData.useTls
                        const url = String(rowDelegate.modelData.host || "")
                        let port = rawPort
                        if (port <= 0) {
                            const m = url.match(/:(\d+)(?:\/|$)/)
                            if (m) port = parseInt(m[1], 10)
                        }
                        if (proto === "web") {
                            const isHttps = url.toLowerCase().startsWith("https://") || (!url.toLowerCase().startsWith("http://") && tls)
                            const eff = port > 0 ? port : (isHttps ? 443 : 80)
                            return (isHttps ? "HTTPS" : "HTTP") + " · :" + eff
                        }
                        if (proto === "ssh")
                            return "SSH · :" + (port > 0 ? port : 22)
                        if (proto === "rdp")
                            return "RDP · :" + (port > 0 ? port : 3389)
                        if (proto === "vnc")
                            return "VNC · :" + (port > 0 ? port : 5900)
                        return proto.toUpperCase()
                    }
                    readonly property bool repeatParentName: rowDelegate.isGroupedChild
                        && String(rowDelegate.modelData.name || "").trim().toLowerCase()
                           === String(rowDelegate.modelData.deviceGroupParentName || "").trim().toLowerCase()

                    // Seamless clipped outer rounded card framing all connections of one device.
                    Item {
                        visible: rowDelegate.isGroupedDevice
                        anchors.fill: parent
                        anchors.topMargin: hostRowRect.outerTop
                        anchors.bottomMargin: hostRowRect.outerBottom
                        clip: true

                        Rectangle {
                            width: parent.width
                            y: rowDelegate.deviceGroupRole === "first" ? 0 : -12
                            height: parent.height + (rowDelegate.deviceGroupRole === "middle" ? 24 : 12)
                            radius: Math.min(7, theme.radius)
                            color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.024 : 0.032)
                            border.width: 1
                            border.color: presentation.dividerColor
                        }
                    }

                    // Tactile per-row hover / selection surface.
                    Rectangle {
                        anchors.fill: parent
                        anchors.leftMargin: rowDelegate.isGroupedDevice ? 3 : 0
                        anchors.rightMargin: rowDelegate.isGroupedDevice ? 3 : 0
                        anchors.topMargin: rowDelegate.isGroupedDevice ? (hostRowRect.outerTop + 2) : 0
                        anchors.bottomMargin: rowDelegate.isGroupedDevice ? (hostRowRect.outerBottom + 2) : 0
                        radius: rowDelegate.isGroupedDevice ? Math.min(5, theme.radius) : Math.min(6, theme.radius)
                        color: rowDelegate.selectedRow
                            ? presentation.selectionColor
                            : (rowMouse.containsMouse ? presentation.hoverBg : "transparent")
                    }

                    // Tree connector line descending from the primary device icon into sibling connections.
                    Rectangle {
                        visible: rowDelegate.deviceGroupRole === "first"
                        width: 1
                        x: hostRowRect.iconCenterX
                        anchors.top: parent.top
                        anchors.topMargin: hostRowRect.outerTop + theme.spacePx(34)
                        anchors.bottom: parent.bottom
                        color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.22)
                    }
                    Rectangle {
                        visible: rowDelegate.isGroupedChild
                        width: 1
                        x: hostRowRect.iconCenterX
                        anchors.top: parent.top
                        anchors.bottom: rowDelegate.deviceGroupRole === "last" ? parent.verticalCenter : parent.bottom
                        anchors.bottomMargin: rowDelegate.deviceGroupRole === "last" ? (hostRowRect.outerBottom / 2) : 0
                        color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.22)
                    }
                    Rectangle {
                        visible: rowDelegate.isGroupedChild
                        height: 1
                        width: presentation.ultraCompactCenter ? 10 : 12
                        x: hostRowRect.iconCenterX
                        y: (parent.height - hostRowRect.outerBottom) / 2
                        color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.22)
                    }
                    Rectangle {
                        visible: rowDelegate.isGroupedChild
                        width: 4
                        height: 4
                        radius: 2
                        x: hostRowRect.iconCenterX + (presentation.ultraCompactCenter ? 9 : 11)
                        y: (parent.height - hostRowRect.outerBottom) / 2 - 1.5
                        color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.65)
                    }

                    // Left selection accent pill (inset so it never clashes with the card border).
                    Rectangle {
                        visible: rowDelegate.selectedRow
                        width: 3
                        height: Math.min(20, parent.height - hostRowRect.outerTop - hostRowRect.outerBottom - 12)
                        radius: Math.min(2, theme.radius)
                        color: theme.accent
                        anchors.left: parent.left
                        anchors.leftMargin: rowDelegate.isGroupedDevice ? 5 : 2
                        y: hostRowRect.outerTop + (parent.height - hostRowRect.outerTop - hostRowRect.outerBottom - height) / 2
                    }

                    HoverHandler { id: hostRowHover }

                    readonly property bool showActions: hostRowHover.hovered || rowDelegate.selectedRow || (hostContextMenu.opened && hostsPane.menuHost && hostsPane.menuHost.id === rowDelegate.modelData.id)

                    MouseArea {
                        id: rowMouse
                        cursorShape: Qt.PointingHandCursor
                        anchors.fill: parent
                        anchors.leftMargin: presentation.ultraCompactCenter ? 16 : 22
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        hoverEnabled: true
                        onClicked: function(mouse) {
                            const id = rowDelegate.modelData.id
                            if (mouse.button === Qt.RightButton) {
                                hostsPane.openHostMenu(rowDelegate.modelData, hostRowRect, mouse.x, mouse.y)
                                return
                            }
                            if (mouse.modifiers & Qt.ShiftModifier) {
                                hostsPane.rangeSelectTo(id)
                            } else if (mouse.modifiers & (Qt.ControlModifier | Qt.MetaModifier)) {
                                hostsPane.toggleMultiSelect(id)
                            } else {
                                hostsPane.clearMultiSelect()
                                hostsPane.selectionAnchorId = id
                                backend.setSelectedId(id)
                            }
                        }
                        onDoubleClicked: function(mouse) {
                            if (mouse.button === Qt.LeftButton)
                                backend.connectById(rowDelegate.modelData.id)
                        }
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.topMargin: hostRowRect.outerTop
                        anchors.bottomMargin: hostRowRect.outerBottom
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
                                visible: !rowDelegate.isGroupedChild && !!(rowDelegate.modelData.effectiveDeviceType)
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

                                TextMetrics {
                                    id: hostNameMetrics
                                    font: hostNameLabel.font
                                    text: hostNameLabel.text
                                }

                                Label {
                                    id: hostNameLabel
                                    text: hostRowRect.repeatParentName
                                        ? hostRowRect.childServiceLabel
                                        : (rowDelegate.modelData.name || "")
                                    font.family: hostRowRect.repeatParentName ? theme.monoFont : Qt.application.font.family
                                    font.pixelSize: theme.fontPx(rowDelegate.isGroupedChild ? 11 : 12)
                                    font.weight: rowDelegate.selectedRow ? Font.Bold : (rowDelegate.isGroupedChild ? Font.Medium : Font.DemiBold)
                                    color: rowDelegate.isGroupedChild && !rowDelegate.selectedRow
                                        ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.84)
                                        : theme.foreground
                                    verticalAlignment: Text.AlignVCenter
                                    elide: Text.ElideRight
                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    Layout.maximumWidth: Math.ceil(hostNameMetrics.advanceWidth) + 4
                                }

                                Rectangle {
                                    visible: rowDelegate.deviceGroupRole === "first" && rowDelegate.deviceGroupCount > 1
                                    Layout.alignment: Qt.AlignVCenter
                                    implicitWidth: Math.max(16, grpCountLbl.implicitWidth + 8)
                                    implicitHeight: 15
                                    radius: Math.min(4, theme.radius)
                                    color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)
                                    border.width: 1
                                    border.color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.30)
                                    Label {
                                        id: grpCountLbl
                                        anchors.centerIn: parent
                                        text: "×" + rowDelegate.deviceGroupCount
                                        font.family: theme.monoFont
                                        font.pixelSize: theme.fontPx(9.5)
                                        font.bold: true
                                        color: theme.accent
                                    }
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
                            Layout.maximumWidth: 140
                            visible: !presentation.compactCenter && !hostRowRect.showActions && (rowDelegate.modelData.group || "") !== "" && backend.groupFilter !== rowDelegate.modelData.group && backend.sortMode !== "group"
                            text: rowDelegate.modelData.group || ""
                            font.pixelSize: theme.fontPx(10)
                            verticalAlignment: Text.AlignVCenter
                            horizontalAlignment: Text.AlignRight
                            color: Qt.rgba(presentation.mutedColor.r, presentation.mutedColor.g, presentation.mutedColor.b, 0.78)
                            elide: Text.ElideLeft
                        }

                        // Inline quick actions (appear on hover or selection, before fixed status/protocol columns).
                        Row {
                            id: inlineActionsRow
                            Layout.alignment: Qt.AlignVCenter
                            visible: hostRowRect.showActions && !presentation.compactCenter
                            spacing: 2
                            z: 3

                            // Check reachability button.
                            Rectangle {
                                width: 24
                                height: 24
                                radius: Math.min(5, theme.radius)
                                color: checkActMouse.containsMouse ? presentation.hoverBg : "transparent"
                                IconGlyph {
                                    anchors.centerIn: parent
                                    name: "activity"
                                    size: 12
                                    color: checkActMouse.containsMouse ? theme.foreground : presentation.mutedColor
                                }
                                MouseArea {
                                    id: checkActMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        backend.setSelectedId(rowDelegate.modelData.id)
                                        backend.probeSelected()
                                    }
                                }
                                ToolTip.visible: checkActMouse.containsMouse
                                ToolTip.text: qsTr("Check")
                            }

                            // Edit button.
                            Rectangle {
                                width: 24
                                height: 24
                                radius: Math.min(5, theme.radius)
                                color: editActMouse.containsMouse ? presentation.hoverBg : "transparent"
                                IconGlyph {
                                    anchors.centerIn: parent
                                    name: "edit"
                                    size: 12
                                    color: editActMouse.containsMouse ? theme.foreground : presentation.mutedColor
                                }
                                MouseArea {
                                    id: editActMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        backend.setSelectedId(rowDelegate.modelData.id)
                                        hostsPane.editHostRequested(rowDelegate.modelData)
                                    }
                                }
                                ToolTip.visible: editActMouse.containsMouse
                                ToolTip.text: qsTr("Edit")
                            }
                        }

                        // Status indicator slot: empty when unchecked; dot for online/checking, wifi-off for offline.
                        Item {
                            Layout.alignment: Qt.AlignVCenter
                            Layout.preferredWidth: 16
                            Layout.preferredHeight: 16

                            Rectangle {
                                objectName: "statusPill_" + (rowDelegate.modelData.id || "")
                                anchors.fill: parent
                                visible: rowDelegate.liveProbeState === "online"
                                    || rowDelegate.liveProbeState === "offline"
                                    || rowDelegate.liveProbeState === "checking"
                                radius: 8
                                color: rowDelegate.liveProbeState === "online"
                                    ? Qt.rgba(presentation.okColor.r, presentation.okColor.g, presentation.okColor.b, 0.2)
                                    : (rowDelegate.liveProbeState === "offline"
                                       ? Qt.rgba(presentation.dangerColor.r, presentation.dangerColor.g, presentation.dangerColor.b, 0.16)
                                       : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16))

                                Rectangle {
                                    visible: rowDelegate.liveProbeState === "online" || rowDelegate.liveProbeState === "checking"
                                    anchors.centerIn: parent
                                    width: 6
                                    height: 6
                                    radius: 3
                                    color: presentation.probeColor(rowDelegate.liveProbeState)
                                }

                                IconGlyph {
                                    visible: rowDelegate.liveProbeState === "offline"
                                    anchors.centerIn: parent
                                    name: "wifi-off"
                                    size: 10
                                    color: presentation.dangerColor
                                }

                                HoverHandler { id: statusDotHover }
                                ToolTip.visible: statusDotHover.hovered
                                ToolTip.text: presentation.probeLabel({
                                    probeState: rowDelegate.liveProbeState,
                                    latencyMs: rowDelegate.liveLatencyMs
                                })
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
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22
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

                        // Fixed overflow menu button at the far right edge.
                        Rectangle {
                            id: moreActBtn
                            objectName: rowDelegate.selectedRow ? "moreButton" : ("moreButton_" + (rowDelegate.modelData.id || ""))
                            Layout.alignment: Qt.AlignVCenter
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22
                            radius: Math.min(5, theme.radius)
                            color: moreActMouse.containsMouse ? presentation.hoverBg : "transparent"
                            z: 3
                            IconGlyph {
                                anchors.centerIn: parent
                                name: "more"
                                size: 13
                                color: moreActMouse.containsMouse ? theme.foreground : presentation.mutedColor
                                opacity: hostRowRect.showActions ? 0.9 : 0.28
                            }
                            MouseArea {
                                id: moreActMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: hostsPane.openHostMenu(rowDelegate.modelData, moreActBtn, 0, moreActBtn.height + 4)
                            }
                            ToolTip.visible: moreActMouse.containsMouse
                            ToolTip.text: qsTr("More actions")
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
