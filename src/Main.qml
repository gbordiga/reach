import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1180
    height: 730
    minimumWidth: 640
    minimumHeight: 480
    visible: true
    title: "Uplink"
    color: theme.background
    onActiveChanged: if (active) backend.refreshTools()

    property var openVncWindows: []
    property var openRdpWindows: []

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color panelColor: theme.colors.lighter_background || theme.background
    readonly property color sidebarColor: theme.colors.dark_background || theme.background
    readonly property color dividerColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)
    readonly property color borderColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.22 : 0.26)
    readonly property color selectionColor: theme.colors.selection || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.16)
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.68 : 0.66)
    readonly property color subtleBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.04 : 0.05)
    readonly property color hoverBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
    readonly property color pressedBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.16)
    readonly property color dangerColor: theme.colors.red || "#e0265c"
    readonly property color okColor: theme.colors.green || "#587539"
    readonly property color warnColor: theme.colors.orange || "#b15c00"

    readonly property bool isCredView: backend.viewMode === "credentials"
    readonly property bool compactWidth: win.width < 1040
    readonly property bool ultraCompact: win.width < 840
    readonly property int minCenterPaneWidth: 220
    readonly property int rawSidebarWidth: sidebarDivider.dragging
        ? sidebarDivider.previewWidth
        : (backend.sidebarWidth > 0 ? backend.sidebarWidth : (win.ultraCompact ? 176 : (win.compactWidth ? 204 : 244)))
    readonly property int rawInspectorWidth: inspectorDivider.dragging
        ? inspectorDivider.previewWidth
        : (backend.inspectorWidth > 0 ? backend.inspectorWidth : (win.ultraCompact ? 228 : (win.compactWidth ? 276 : 336)))
    readonly property int effectiveSidebarWidth: Math.max(176, Math.min(rawSidebarWidth, Math.max(176, win.width - minCenterPaneWidth - Math.min(rawInspectorWidth, Math.max(228, win.width - minCenterPaneWidth - 178)) - 2)))
    readonly property int effectiveInspectorWidth: Math.max(228, Math.min(rawInspectorWidth, Math.max(228, win.width - minCenterPaneWidth - effectiveSidebarWidth - 2)))
    readonly property bool compactSidebar: sidebarPane.width < 200
    readonly property bool ultraCompactCenter: centerStack.width < 340
    readonly property bool compactCenter: centerStack.width < 480
    readonly property bool compactInspector: inspectorPane.width < 260
    readonly property bool dialogOpen: connectionDialog.opened || credentialDialog.opened
        || workspaceDialog.opened || deleteDialog.opened || groupCredDialog.opened
        || groupIconDialog.opened
        || rdpLoginDialog.opened || unreachableDialog.opened
        || groupDialog.opened || folderPickerDialog.opened || settingsDialog.opened
    readonly property bool modalOpen: dialogOpen || importExportPopup.opened
        || workspacePopup.opened || hostMoreMenu.opened || groupContextMenu.opened
        || sidebarTransferMenu.opened || help.opened
    readonly property bool typing: searchField.activeFocus || credSearchField.activeFocus || modalOpen

    readonly property var selected: backend.selectedConnection
    readonly property bool hasSelection: !!selected && !!selected.id
    readonly property var selectedCred: backend.selectedCredential
    readonly property bool hasCredSelection: !!selectedCred && !!selectedCred.id
    readonly property bool isSpecificGroup: !backend.groupFilter.startsWith("__")

    function wsColorHex(name) {
        switch (name) {
        case "green": return theme.colors.green || "#587539"
        case "orange": return theme.colors.orange || "#b15c00"
        case "red": return theme.colors.red || "#e0265c"
        case "cyan": return theme.colors.cyan || "#007197"
        case "magenta": return theme.colors.magenta || "#9854f1"
        default: return theme.colors.blue || "#2a74d8"
        }
    }

    function protoColor(proto) {
        switch (proto) {
        case "ssh": return theme.colors.green || theme.accent
        case "rdp": return theme.colors.blue || theme.accent
        case "vnc": return theme.colors.orange || theme.accent
        case "web": return theme.colors.cyan || theme.accent
        default: return theme.accent
        }
    }

    function formatLastConnected(iso) {
        const _lang = translator.language
        if (!iso || iso === "")
            return qsTr("Never")
        const dt = new Date(iso)
        if (isNaN(dt.getTime()))
            return iso
        return dt.toLocaleString(Qt.locale(), Locale.ShortFormat)
    }

    function probeColor(state) {
        if (state === "online") return win.okColor
        if (state === "offline") return win.dangerColor
        if (state === "checking") return theme.accent
        return Qt.rgba(win.mutedColor.r, win.mutedColor.g, win.mutedColor.b, 0.42)
    }

    function probeLabel(conn) {
        if (!conn || !conn.probeState)
            return qsTr("Not checked")
        if (conn.probeState === "checking")
            return qsTr("Checking…")
        if (conn.probeState === "online") {
            const _lang = translator.language
            const ms = conn.latencyMs >= 0 ? conn.latencyMs.toLocaleString(Qt.locale(), 'f', 0) : "0"
            return qsTr("Reachable (%1 ms)").arg(ms)
        }
        if (conn.probeState === "offline")
            return qsTr("Unreachable")
        return qsTr("Not checked")
    }

    function deviceIcon(type) {
        switch (type) {
        case "server": return "server"
        case "pc": return "monitor"
        case "laptop": return "laptop"
        case "network": return "network"
        case "router": return "router"
        case "switch": return "switch"
        case "firewall": return "shield"
        case "ap": return "wifi"
        case "hypervisor": return "cpu"
        case "container": return "box"
        case "database": return "database"
        case "storage": return "hard-drive"
        case "printer": return "printer"
        case "camera": return "video"
        case "ups": return "zap"
        case "industrial": return "factory"
        case "cloud": return "cloud"
        default: return ""
        }
    }

    function deviceTypeName(type) {
        switch (type) {
        case "server": return qsTr("Server")
        case "pc": return qsTr("PC / Workstation")
        case "laptop": return qsTr("Laptop")
        case "network": return qsTr("Network")
        case "router": return qsTr("Router")
        case "switch": return qsTr("Switch")
        case "firewall": return qsTr("Firewall")
        case "ap": return qsTr("Access Point")
        case "hypervisor": return qsTr("Hypervisor")
        case "container": return qsTr("Container")
        case "database": return qsTr("Database")
        case "storage": return qsTr("Storage / NAS")
        case "printer": return qsTr("Printer")
        case "camera": return qsTr("Camera / NVR")
        case "ups": return qsTr("UPS / Power")
        case "industrial": return qsTr("Industrial / PLC")
        case "cloud": return qsTr("Cloud")
        default: return ""
        }
    }

    function deviceTypeLabel(conn) {
        if (!conn || !conn.effectiveDeviceType)
            return ""
        const base = deviceTypeName(conn.effectiveDeviceType)
        if (base === "")
            return ""
        if (conn.deviceTypeSourceKind === "group")
            return qsTr("%1 (group)").arg(base)
        return conn.deviceTypeInferred ? qsTr("%1 (auto)").arg(base) : base
    }

    function credSourceLabel(resolved) {
        if (!resolved || !resolved.sourceKind || resolved.sourceKind === "none")
            return qsTr("Prompt on connect")
        if (resolved.sourceKind === "missing")
            return qsTr("Missing credential reference")
        if (resolved.sourceKind === "custom")
            return qsTr("Custom override")
        if (resolved.sourceKind === "linked")
            return qsTr("Linked · %1").arg(resolved.credentialName || "")
        if (resolved.sourceKind === "group")
            return qsTr("Inherited from %1").arg(resolved.sourceLabel || "")
        if (resolved.sourceKind === "workspace")
            return qsTr("Workspace default · %1").arg(resolved.sourceLabel || "")
        return qsTr("Prompt on connect")
    }

    function activeViewTitle() {
        if (backend.groupFilter === "__favorites__") return qsTr("Favorites")
        if (backend.groupFilter === "__recent__") return qsTr("Recent")
        if (backend.groupFilter === "__all__") return qsTr("All hosts")
        return backend.groupFilter
    }

    function currentGroupDefaultCredName() {
        for (let i = 0; i < backend.groups.length; ++i) {
            if (backend.groups[i].path === backend.groupFilter)
                return backend.groups[i].defaultCredentialName || ""
        }
        return ""
    }

    function currentGroupDefaultCredId() {
        for (let i = 0; i < backend.groups.length; ++i) {
            if (backend.groups[i].path === backend.groupFilter)
                return backend.groups[i].defaultCredentialId || ""
        }
        return ""
    }

    // Keep search inputs synced when backend resets queries (workspace switch / Reset filters).
    Connections {
        target: backend
        function onFilterChanged() {
            if (searchField.text !== backend.searchQuery)
                searchField.text = backend.searchQuery
            if (credSearchField.text !== backend.credentialSearchQuery)
                credSearchField.text = backend.credentialSearchQuery
        }
        function onSelectionChanged() {
            const items = backend.hostRows
            for (let i = 0; i < items.length; ++i) {
                if (items[i].rowType === "host" && items[i].id === backend.selectedId) {
                    listView.positionViewAtIndex(i, ListView.Contain)
                    break
                }
            }
        }
        function onCredentialSelectionChanged() {
            const items = backend.credentials
            for (let i = 0; i < items.length; ++i) {
                if (items[i].id === backend.selectedCredentialId) {
                    credListView.positionViewAtIndex(i, ListView.Contain)
                    break
                }
            }
        }
        function onLaunchUnreachable(id, name, protocol, targetDisplay, reason) {
            unreachableDialog.openUnreachable(id, name, protocol, targetDisplay, reason)
        }
        function onLaunchFailed(id, name, protocol, reason) {
            unreachableDialog.openLaunchError(id, name, protocol, reason)
        }
        function onRdpLoginRequested(id, promptInfo) {
            rdpLoginDialog.openFor(promptInfo)
        }
        function onRdpErrorDialog(id, name, reason, certError) {
            unreachableDialog.openLaunchError(id, name, "rdp", reason)
        }
        function onRdpSessionRequested(session) {
            const comp = Qt.createComponent("qrc:/RdpViewerWindow.qml")
            if (comp.status !== Component.Ready) {
                console.warn("RdpViewerWindow load error:", comp.errorString())
                return
            }
            const viewer = comp.createObject(null, { session: session }) as Window
            if (!viewer) {
                console.warn("RdpViewerWindow createObject returned null")
                return
            }
            win.openRdpWindows = win.openRdpWindows.concat([viewer])
            viewer.closing.connect(function() {
                win.openRdpWindows = win.openRdpWindows.filter(function(w) { return w !== viewer })
            })
            if (session && session.startFullscreen)
                viewer.showFullScreen()
            else
                viewer.show()
            viewer.raise()
            viewer.requestActivate()
        }
        function onVncSessionRequested(session) {
            const comp = Qt.createComponent("qrc:/VncViewerWindow.qml")
            if (comp.status !== Component.Ready) {
                console.warn("VncViewerWindow load error:", comp.errorString())
                return
            }
            const viewer = comp.createObject(null, { session: session }) as Window
            if (!viewer) {
                console.warn("VncViewerWindow createObject returned null")
                return
            }
            win.openVncWindows = win.openVncWindows.concat([viewer])
            viewer.closing.connect(function() {
                win.openVncWindows = win.openVncWindows.filter(function(w) { return w !== viewer })
            })
            viewer.show()
            viewer.raise()
            viewer.requestActivate()
        }
    }

    function missingClientTitle(proto) {
        switch (proto) {
        case "vnc": return qsTr("VNC client not installed")
        case "ssh": return qsTr("SSH client not installed")
        case "web": return qsTr("No browser launcher found")
        default: return ""
        }
    }

    function missingClientDetail(proto) {
        switch (proto) {
        case "vnc": return qsTr("Requires tigervnc (or remmina / krdc).")
        case "ssh": return qsTr("Requires openssh.")
        case "web": return qsTr("Requires Chromium or Chrome.")
        default: return ""
        }
    }

    function hostOptionsSummary(conn) {
        if (!conn) return ""
        const parts = []
        if (conn.protocol === "rdp") {
            if (conn.fullscreen) parts.push(qsTr("Fullscreen"))
            if (conn.audio) parts.push(qsTr("Audio"))
            if (conn.dynamicRes === false) parts.push(qsTr("Fixed resolution"))
            if (conn.ignoreCert) parts.push(qsTr("Cert: ignore"))
        } else if (conn.protocol === "ssh" && conn.extraArgs) {
            parts.push(conn.extraArgs)
        } else if (conn.protocol === "web" && conn.useTls === false) {
            parts.push(qsTr("HTTP"))
        }
        return parts.join(" · ")
    }

    function contrastOn(c) {
        const lum = 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b
        return lum > 0.55 ? "#000000" : "#ffffff"
    }

    // Shortcuts.
    Shortcut { sequence: "?"; enabled: !searchField.activeFocus && !credSearchField.activeFocus && (!win.modalOpen || help.opened); onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "F1"; enabled: !win.dialogOpen; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+?"; enabled: !win.dialogOpen; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+,"; enabled: !win.dialogOpen || settingsDialog.opened; onActivated: settingsDialog.opened ? settingsDialog.close() : settingsDialog.openSettings() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+W"; enabled: !win.dialogOpen; onActivated: help.opened ? help.close() : Qt.quit() }
    Shortcut {
        sequence: "V"
        enabled: !win.typing
        onActivated: backend.setViewMode(win.isCredView ? "hosts" : "credentials")
    }
    Shortcut {
        sequence: "N"
        enabled: !win.typing
        onActivated: win.isCredView ? credentialDialog.openNew() : connectionDialog.openNew(backend.groupFilter)
    }
    Shortcut {
        sequence: "Ctrl+N"
        enabled: !win.modalOpen
        onActivated: win.isCredView ? credentialDialog.openNew() : connectionDialog.openNew(backend.groupFilter)
    }
    Shortcut {
        sequence: "E"
        enabled: !win.typing && (win.isCredView ? win.hasCredSelection : win.hasSelection)
        onActivated: win.isCredView ? credentialDialog.openEdit(win.selectedCred) : connectionDialog.openEdit(win.selected)
    }
    Shortcut {
        sequence: "Ctrl+E"
        enabled: !win.modalOpen && (win.isCredView ? win.hasCredSelection : win.hasSelection)
        onActivated: win.isCredView ? credentialDialog.openEdit(win.selectedCred) : connectionDialog.openEdit(win.selected)
    }
    Shortcut { sequence: "I"; enabled: !win.typing; onActivated: importExportPopup.openImport() }
    Shortcut { sequence: "Ctrl+I"; enabled: !win.modalOpen; onActivated: importExportPopup.openImport() }
    Shortcut { sequence: "Ctrl+Shift+E"; enabled: !win.modalOpen; onActivated: importExportPopup.openExport() }
    Shortcut {
        sequence: "/"
        enabled: !win.typing
        onActivated: win.isCredView ? credSearchField.forceActiveFocus() : searchField.forceActiveFocus()
    }
    Shortcut {
        sequence: "Ctrl+F"
        enabled: !win.modalOpen
        onActivated: win.isCredView ? credSearchField.forceActiveFocus() : searchField.forceActiveFocus()
    }
    Shortcut { sequence: "Up"; enabled: !win.typing; onActivated: backend.selectRelative(-1) }
    Shortcut { sequence: "Down"; enabled: !win.typing; onActivated: backend.selectRelative(1) }
    Shortcut { sequence: "K"; enabled: !win.typing; onActivated: backend.selectRelative(-1) }
    Shortcut { sequence: "J"; enabled: !win.typing; onActivated: backend.selectRelative(1) }
    Shortcut { sequence: "Return"; enabled: !win.typing && !win.isCredView && win.hasSelection; onActivated: backend.connectSelected() }
    Shortcut { sequence: "Space"; enabled: !win.typing && !win.isCredView && win.hasSelection; onActivated: backend.connectSelected() }
    Shortcut { sequence: "P"; enabled: !win.typing && !win.isCredView && win.hasSelection; onActivated: backend.probeSelected() }
    Shortcut { sequence: "Shift+P"; enabled: !win.typing && !win.isCredView && backend.filteredCount > 0; onActivated: backend.probeVisible() }
    Shortcut { sequence: "F"; enabled: !win.typing && !win.isCredView && win.hasSelection; onActivated: backend.toggleFavorite(win.selected.id) }
    Shortcut { sequence: "C"; enabled: !win.typing && !win.isCredView && win.hasSelection; onActivated: backend.copyTarget(win.selected.id) }
    Shortcut {
        sequence: "D"
        enabled: !win.typing && (win.isCredView ? win.hasCredSelection : win.hasSelection)
        onActivated: win.isCredView ? backend.duplicateCredential(win.selectedCred.id) : backend.duplicateConnection(win.selected.id)
    }
    Shortcut {
        sequence: "Delete"
        enabled: !win.typing && (win.isCredView ? win.hasCredSelection : win.hasSelection)
        onActivated: win.isCredView ? deleteDialog.openForCredential(win.selectedCred) : deleteDialog.openForHost(win.selected)
    }
    Shortcut { sequences: [StandardKey.Undo]; enabled: !win.typing; onActivated: backend.undo() }
    Shortcut { sequences: [StandardKey.Redo]; enabled: !win.typing; onActivated: backend.redo() }
    Shortcut { sequence: "1"; enabled: !win.typing && !win.isCredView; onActivated: backend.setProtocolFilter("all") }
    Shortcut { sequence: "2"; enabled: !win.typing && !win.isCredView; onActivated: backend.setProtocolFilter("ssh") }
    Shortcut { sequence: "3"; enabled: !win.typing && !win.isCredView; onActivated: backend.setProtocolFilter("rdp") }
    Shortcut { sequence: "4"; enabled: !win.typing && !win.isCredView; onActivated: backend.setProtocolFilter("vnc") }
    Shortcut { sequence: "5"; enabled: !win.typing && !win.isCredView; onActivated: backend.setProtocolFilter("web") }
    Shortcut {
        sequence: "Escape"
        enabled: !win.dialogOpen
        onActivated: {
            if (help.opened) {
                help.close()
            } else if (groupContextMenu.opened) {
                groupContextMenu.close()
            } else if (sidebarTransferMenu.opened) {
                sidebarTransferMenu.close()
            } else if (hostMoreMenu.opened) {
                hostMoreMenu.close()
            } else if (importExportPopup.opened) {
                importExportPopup.close()
            } else if (workspacePopup.opened) {
                workspacePopup.close()
            } else if (searchField.activeFocus) {
                if (searchField.text !== "") searchField.text = ""
                searchField.focus = false
            } else if (credSearchField.activeFocus) {
                if (credSearchField.text !== "") credSearchField.text = ""
                credSearchField.focus = false
            } else if (!win.isCredView && backend.searchQuery !== "") {
                backend.setSearchQuery("")
            } else if (win.isCredView && backend.credentialSearchQuery !== "") {
                backend.setCredentialSearchQuery("")
            }
        }
    }

    Item {
        id: rootItem
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // === LEFT NAVIGATION RAIL ===
                Rectangle {
                    id: sidebarPane
                    objectName: "sidebarPane"
                    Layout.preferredWidth: win.effectiveSidebarWidth
                    Layout.fillHeight: true
                    color: win.sidebarColor

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: win.compactSidebar ? 8 : 12
                        spacing: 10

                        // Minimal typographic brand bar above workspace switcher.
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.leftMargin: 2
                            Layout.rightMargin: 2
                            spacing: 6

                            Label {
                                text: "Uplink"
                                font.family: theme.monoFont
                                font.pixelSize: theme.fontPx(15)
                                font.bold: true
                                font.letterSpacing: -0.4
                                color: theme.foreground
                                Layout.alignment: Qt.AlignVCenter
                            }

                            Item { Layout.fillWidth: true }

                            Label {
                                objectName: "versionLabel"
                                visible: !win.compactSidebar
                                text: "v" + Qt.application.version
                                font.family: theme.monoFont
                                font.pixelSize: theme.fontPx(10)
                                color: theme.textFaint
                                Layout.alignment: Qt.AlignVCenter
                            }
                        }

                        // Workspace Switcher header.
                        Rectangle {
                            id: wsSwitcher
                            objectName: "workspaceSwitcher"
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.max(theme.spacePx(46), wsInfoCol.implicitHeight + 14)
                            radius: Math.min(6, theme.radius)
                            color: wsMouse.containsMouse ? win.hoverBg : win.panelColor
                            border.width: 1
                            border.color: wsMouse.containsMouse ? theme.accent : win.borderColor
                            Accessible.role: Accessible.Button
                            Accessible.name: backend.activeWorkspace.name || "Uplink"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 10

                                Rectangle {
                                    Layout.preferredWidth: 10
                                    Layout.preferredHeight: 10
                                    radius: 5
                                    color: win.wsColorHex(backend.activeWorkspace.color || "blue")
                                }

                                ColumnLayout {
                                    id: wsInfoCol
                                    Layout.fillWidth: true
                                    spacing: 0

                                    Label {
                                        Layout.fillWidth: true
                                        text: backend.activeWorkspace.name || "Uplink"
                                        font.pixelSize: theme.fontPx(12)
                                        font.bold: true
                                        elide: Text.ElideRight
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Workspace · %Ln hosts", "", backend.totalCount)
                                        font.pixelSize: theme.fontPx(10)
                                        color: win.mutedColor
                                        elide: Text.ElideRight
                                    }
                                }

                                IconGlyph {
                                    name: "chevron-down"
                                    size: 14
                                    color: win.mutedColor
                                }
                            }

                            MouseArea {
                                cursorShape: Qt.PointingHandCursor
                                id: wsMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: workspacePopup.opened ? workspacePopup.close() : workspacePopup.open()
                            }
                        }

                        // Segmented mode toggle: Hosts | Credentials.
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: theme.spacePx(34)
                            radius: Math.min(6, theme.radius)
                            color: win.subtleBg
                            border.width: 1
                            border.color: win.dividerColor

                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 3
                                spacing: 3

                                Rectangle {
                                    id: hostsTab
                                    objectName: "hostsTab"
                                    implicitWidth: hostsTabRow.implicitWidth + (win.compactWidth ? 12 : 20)
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    radius: Math.min(4, theme.radius)
                                    color: !win.isCredView ? theme.background : (hostsTabHover.hovered ? win.hoverBg : "transparent")
                                    border.width: !win.isCredView ? 1 : 0
                                    border.color: win.dividerColor

                                    HoverHandler { id: hostsTabHover }

                                    RowLayout {
                                        id: hostsTabRow
                                        anchors.centerIn: parent
                                        spacing: win.compactWidth ? 4 : 5
                                        IconGlyph {
                                            name: "server"
                                            size: 13
                                            color: !win.isCredView ? theme.accent : win.mutedColor
                                        }
                                        Label {
                                            text: qsTr("Hosts")
                                            font.pixelSize: theme.fontPx(win.compactWidth ? 11 : 12)
                                            font.bold: !win.isCredView
                                            color: !win.isCredView ? theme.foreground : win.mutedColor
                                            elide: Text.ElideRight
                                            Layout.maximumWidth: Math.max(24, hostsTab.width - 28)
                                        }
                                    }
                                    MouseArea {
                                        cursorShape: Qt.PointingHandCursor
                                        anchors.fill: parent
                                        onClicked: backend.setViewMode("hosts")
                                    }
                                }

                                Rectangle {
                                    id: credsTab
                                    objectName: "credentialsTab"
                                    implicitWidth: credsTabRow.implicitWidth + (win.compactWidth ? 12 : 20)
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    radius: Math.min(4, theme.radius)
                                    color: win.isCredView ? theme.background : (credsTabHover.hovered ? win.hoverBg : "transparent")
                                    border.width: win.isCredView ? 1 : 0
                                    border.color: win.dividerColor

                                    HoverHandler { id: credsTabHover }

                                    RowLayout {
                                        id: credsTabRow
                                        anchors.centerIn: parent
                                        spacing: win.compactWidth ? 4 : 5
                                        IconGlyph {
                                            name: "key"
                                            size: 13
                                            color: win.isCredView ? theme.accent : win.mutedColor
                                        }
                                        Label {
                                            text: qsTr("Credentials")
                                            font.pixelSize: theme.fontPx(win.compactWidth ? 11 : 12)
                                            font.bold: win.isCredView
                                            color: win.isCredView ? theme.foreground : win.mutedColor
                                            elide: Text.ElideRight
                                            Layout.maximumWidth: Math.max(24, credsTab.width - 28)
                                        }
                                    }
                                    MouseArea {
                                        cursorShape: Qt.PointingHandCursor
                                        anchors.fill: parent
                                        onClicked: backend.setViewMode("credentials")
                                    }
                                }
                            }
                        }

                        // Hosts sidebar content.
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: !win.isCredView
                            spacing: 6

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                Repeater {
                                    model: [
                                        { key: "__all__", icon: "grid", label: qsTr("All hosts"), count: backend.totalCount },
                                        { key: "__favorites__", icon: "star", label: qsTr("Favorites"), count: backend.favoriteCount },
                                        { key: "__recent__", icon: "clock", label: qsTr("Recent"), count: backend.recentCount }
                                    ]
                                    delegate: Rectangle {
                                        required property var modelData
                                        readonly property bool active: backend.groupFilter === modelData.key
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: theme.spacePx(33)
                                        radius: Math.min(4, theme.radius)
                                        color: ungrpDrop.containsDrag
                                            ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                                            : (active ? win.selectionColor : (quickRowHover.hovered ? win.hoverBg : "transparent"))
                                        border.width: ungrpDrop.containsDrag ? 1.5 : 0
                                        border.color: theme.accent

                                        HoverHandler { id: quickRowHover }

                                        DropArea {
                                            id: ungrpDrop
                                            anchors.fill: parent
                                            keys: ["uplink/host"]
                                            enabled: modelData.key === "__all__"
                                            onDropped: function(drop) {
                                                if (drop.source === hostDragProxy && hostDragProxy.hostId !== "")
                                                    backend.moveConnectionToGroup(hostDragProxy.hostId, "")
                                            }
                                        }

                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.leftMargin: 10
                                            anchors.rightMargin: 10
                                            spacing: 8

                                            IconGlyph {
                                                name: active && modelData.icon === "star" ? "star-filled" : modelData.icon
                                                size: 14
                                                color: active ? theme.accent : win.mutedColor
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: modelData.label
                                                font.pixelSize: theme.fontPx(12)
                                                font.bold: active
                                                elide: Text.ElideRight
                                            }
                                            Label {
                                                text: {
                                                    const _lang = translator.language
                                                    return modelData.count.toLocaleString(Qt.locale(), 'f', 0)
                                                }
                                                font.family: theme.monoFont
                                                font.pixelSize: theme.fontPx(11)
                                                color: active ? theme.foreground : win.mutedColor
                                            }
                                        }
                                        MouseArea {
                                            cursorShape: Qt.PointingHandCursor
                                            anchors.fill: parent
                                            onClicked: backend.setGroupFilter(modelData.key)
                                        }
                                    }
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 1
                                color: win.dividerColor
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.leftMargin: 8
                                Layout.rightMargin: 4
                                spacing: 4

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("GROUPS")
                                    font.pixelSize: theme.fontPx(10)
                                    font.bold: true
                                    font.letterSpacing: 0.9
                                    color: win.mutedColor
                                }

                                Button {
                                    objectName: "newFolderButton"
                                    flat: true
                                    implicitWidth: 24
                                    implicitHeight: 24
                                    topInset: 0
                                    bottomInset: 0
                                    padding: 0
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.NoFocus
                                    Accessible.name: qsTr("New folder")
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("New folder")
                                    onClicked: groupDialog.openCreate(win.isSpecificGroup ? backend.groupFilter : "", true)
                                    contentItem: Item {
                                        IconGlyph { anchors.centerIn: parent; name: "folder-plus"; size: 13; color: win.mutedColor }
                                    }
                                }
                            }

                            ListView {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                spacing: 1
                                model: backend.groupTree
                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                                delegate: Rectangle {
                                    id: grpRowRect
                                    required property int index
                                    required property var modelData
                                    objectName: "groupRow_" + index
                                    readonly property bool active: backend.groupFilter === modelData.path
                                    readonly property bool rowHovered: grpHover.hovered
                                    width: ListView.view.width
                                    height: theme.spacePx(31)
                                    radius: Math.min(4, theme.radius)
                                    color: grpDrop.containsDrag
                                        ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                                        : (active ? win.selectionColor : (rowHovered ? win.hoverBg : "transparent"))
                                    border.width: grpDrop.containsDrag ? 1.5 : 0
                                    border.color: theme.accent

                                    HoverHandler { id: grpHover }

                                    DropArea {
                                        id: grpDrop
                                        anchors.fill: parent
                                        keys: ["uplink/host"]
                                        onDropped: function(drop) {
                                            if (drop.source === hostDragProxy && hostDragProxy.hostId !== "")
                                                backend.moveConnectionToGroup(hostDragProxy.hostId, modelData.path)
                                        }
                                    }

                                    // Background click/right-click placed beneath RowLayout so child buttons receive clicks.
                                    MouseArea {
                                        cursorShape: Qt.PointingHandCursor
                                        anchors.fill: parent
                                        z: 0
                                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                                        onClicked: function(mouse) {
                                            if (mouse.button === Qt.RightButton)
                                                groupContextMenu.openFor(modelData.path, modelData.count, grpRowRect, mouse.x, mouse.y)
                                            else
                                                backend.setGroupFilter(modelData.path)
                                        }
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 6 + modelData.depth * 14
                                        anchors.rightMargin: 6
                                        spacing: 4
                                        z: 1

                                        Item {
                                            Layout.preferredWidth: 16
                                            Layout.preferredHeight: 16
                                            IconGlyph {
                                                anchors.centerIn: parent
                                                visible: modelData.hasChildren
                                                name: modelData.expanded ? "chevron-down" : "chevron-right"
                                                size: 12
                                                color: win.mutedColor
                                            }
                                            MouseArea {
                                                cursorShape: Qt.PointingHandCursor
                                                anchors.fill: parent
                                                enabled: modelData.hasChildren
                                                onClicked: backend.toggleGroupExpanded(modelData.path)
                                            }
                                        }

                                        IconGlyph {
                                            name: (modelData.effectiveDeviceType || "") !== ""
                                                ? win.deviceIcon(modelData.effectiveDeviceType)
                                                : "folder"
                                            size: 13
                                            color: active ? theme.accent : win.mutedColor
                                            opacity: modelData.deviceTypeInherited ? 0.72 : 1.0
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            text: modelData.label
                                            font.pixelSize: theme.fontPx(12)
                                            font.bold: active
                                            elide: Text.ElideRight
                                        }

                                        Item {
                                            visible: !win.compactWidth
                                            Layout.preferredWidth: 20
                                            Layout.preferredHeight: 20
                                            opacity: (grpRowRect.rowHovered || grpRowRect.active) ? 1.0 : 0.0
                                            IconGlyph { anchors.centerIn: parent; name: "folder-plus"; size: 12; color: win.mutedColor }
                                            MouseArea {
                                                anchors.fill: parent
                                                enabled: grpRowRect.rowHovered || grpRowRect.active
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: groupDialog.openCreate(modelData.path, true)
                                            }
                                        }

                                        Item {
                                            id: grpMoreHandle
                                            objectName: "groupMoreButton_" + grpRowRect.index
                                            Layout.preferredWidth: 20
                                            Layout.preferredHeight: 20
                                            opacity: (grpRowRect.rowHovered || grpRowRect.active) ? 1.0 : 0.0
                                            IconGlyph { anchors.centerIn: parent; name: "more"; size: 12; color: win.mutedColor }
                                            MouseArea {
                                                anchors.fill: parent
                                                enabled: grpRowRect.rowHovered || grpRowRect.active
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: groupContextMenu.openFor(modelData.path, modelData.count, grpMoreHandle, 0, grpMoreHandle.height)
                                            }
                                        }

                                        IconGlyph {
                                            visible: modelData.defaultCredentialId !== ""
                                            name: "key"
                                            size: 11
                                            color: theme.accent
                                        }

                                        Label {
                                            text: {
                                                const _lang = translator.language
                                                return modelData.count.toLocaleString(Qt.locale(), 'f', 0)
                                            }
                                            font.family: theme.monoFont
                                            font.pixelSize: theme.fontPx(10)
                                            color: active ? theme.foreground : win.mutedColor
                                        }
                                    }
                                }

                                Label {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    anchors.top: parent.top
                                    anchors.topMargin: 16
                                    visible: backend.groupTree.length === 0
                                    text: qsTr("No groups yet")
                                    font.pixelSize: theme.fontPx(12)
                                    color: win.mutedColor
                                }
                            }
                        }

                        // Credentials sidebar summary.
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: win.isCredView
                            spacing: 10

                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: credTipCol.implicitHeight + 20
                                radius: Math.min(6, theme.radius)
                                color: win.panelColor
                                border.width: 1
                                border.color: win.borderColor

                                ColumnLayout {
                                    id: credTipCol
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 6

                                    RowLayout {
                                        spacing: 6
                                        IconGlyph {
                                            name: "lock"
size: 13
                                            color: theme.accent
                                        }
                                        Label {
                                            text: qsTr("Centralized vault")
                                            font.pixelSize: theme.fontPx(12)
                                            font.bold: true
                                        }
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        wrapMode: Text.Wrap
                                        font.pixelSize: theme.fontPx(11)
                                        color: win.mutedColor
                                        text: qsTr("Define reusable identities once and assign them to groups or hosts. Secrets live exclusively in your OS keyring.")
                                    }
                                }
                            }

                            Label {
                                Layout.leftMargin: 6
                                text: qsTr("%Ln credentials", "", backend.credentialCount)
                                font.pixelSize: theme.fontPx(11)
                                color: win.mutedColor
                            }

                            Item { Layout.fillHeight: true }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 1
                            color: win.dividerColor
                        }

                        // Two-tier bottom actions: primary contextual CTA + evenly spaced utilities.
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Button {
                                id: newBtn
                                objectName: "newButton"
                                readonly property string actionLabel: win.isCredView ? qsTr("New credential") : qsTr("New host")
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                implicitHeight: theme.spacePx(34)
                                topInset: 0
                                bottomInset: 0
                                verticalPadding: 0
                                leftPadding: 10
                                rightPadding: 10
                                clip: true
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                Accessible.name: actionLabel
                                ToolTip.visible: hovered && newBtnLabel.truncated
                                ToolTip.text: actionLabel
                                onClicked: win.isCredView ? credentialDialog.openNew() : connectionDialog.openNew(backend.groupFilter)
                                background: Rectangle {
                                    radius: Math.min(6, theme.radius)
                                    color: newBtn.down ? win.pressedBg : (newBtn.hovered ? win.hoverBg : win.panelColor)
                                    border.width: 1
                                    border.color: newBtn.hovered ? theme.accent : win.borderColor
                                }
                                contentItem: RowLayout {
                                    spacing: 6
                                    Item { Layout.fillWidth: true }
                                    IconGlyph {
                                        name: "plus"
                                        size: 13
                                        color: theme.accent
                                    }
                                    Label {
                                        id: newBtnLabel
                                        text: newBtn.actionLabel
                                        font.pixelSize: theme.fontPx(12)
                                        font.bold: true
                                        color: theme.foreground
                                        elide: Text.ElideRight
                                        Layout.maximumWidth: Math.max(0, newBtn.availableWidth - 19)
                                    }
                                    Item { Layout.fillWidth: true }
                                }
                            }

                            RowLayout {
                                id: sidebarUtilityRow
                                objectName: "sidebarUtilityRow"
                                Layout.fillWidth: true
                                Layout.preferredHeight: theme.spacePx(30)
                                spacing: 4

                                Button {
                                    id: transferBtn
                                    objectName: "transferMenuButton"
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    Layout.preferredHeight: theme.spacePx(30)
                                    Layout.alignment: Qt.AlignVCenter
                                    implicitHeight: theme.spacePx(30)
                                    topInset: 0
                                    bottomInset: 0
                                    padding: 0
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.NoFocus
                                    Accessible.name: qsTr("Import / Export")
                                    ToolTip.visible: hovered && !sidebarTransferMenu.opened
                                    ToolTip.text: qsTr("Import / Export")
                                    onClicked: sidebarTransferMenu.opened ? sidebarTransferMenu.close() : sidebarTransferMenu.openFor(transferBtn)
                                    background: Rectangle {
                                        implicitHeight: theme.spacePx(30)
                                        radius: Math.min(4, theme.radius)
                                        color: transferBtn.down ? win.pressedBg : ((transferBtn.hovered || sidebarTransferMenu.opened) ? win.hoverBg : "transparent")
                                    }
                                    contentItem: Item {
                                        RowLayout {
                                            anchors.centerIn: parent
                                            spacing: 2
                                            IconGlyph {
                                                name: "arrow-up-down"
                                                size: 14
                                                color: (transferBtn.hovered || sidebarTransferMenu.opened) ? theme.foreground : win.mutedColor
                                            }
                                            IconGlyph {
                                                name: "chevron-down"
                                                size: 9
                                                color: (transferBtn.hovered || sidebarTransferMenu.opened) ? theme.foreground : win.mutedColor
                                            }
                                        }
                                    }
                                }

                                Button {
                                    id: settingsBtn
                                    objectName: "settingsButton"
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    Layout.preferredHeight: theme.spacePx(30)
                                    Layout.alignment: Qt.AlignVCenter
                                    implicitHeight: theme.spacePx(30)
                                    topInset: 0
                                    bottomInset: 0
                                    padding: 0
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.NoFocus
                                    Accessible.name: qsTr("Settings")
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("Settings")
                                    onClicked: settingsDialog.opened ? settingsDialog.close() : settingsDialog.openSettings()
                                    background: Rectangle {
                                        implicitHeight: theme.spacePx(30)
                                        radius: Math.min(4, theme.radius)
                                        color: settingsBtn.down ? win.pressedBg : (settingsBtn.hovered ? win.hoverBg : "transparent")
                                    }
                                    contentItem: Item {
                                        IconGlyph {
                                            anchors.centerIn: parent
                                            name: "settings"
                                            size: 14
                                            color: settingsBtn.hovered ? theme.foreground : win.mutedColor
                                        }
                                    }
                                }

                                Button {
                                    id: shortcutsBtn
                                    objectName: "shortcutsButton"
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    Layout.preferredHeight: theme.spacePx(30)
                                    Layout.alignment: Qt.AlignVCenter
                                    implicitHeight: theme.spacePx(30)
                                    topInset: 0
                                    bottomInset: 0
                                    padding: 0
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.NoFocus
                                    Accessible.name: qsTr("Keyboard shortcuts")
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("Keyboard shortcuts")
                                    onClicked: help.opened ? help.close() : help.open()
                                    background: Rectangle {
                                        implicitHeight: theme.spacePx(30)
                                        radius: Math.min(4, theme.radius)
                                        color: shortcutsBtn.down ? win.pressedBg : (shortcutsBtn.hovered ? win.hoverBg : "transparent")
                                    }
                                    contentItem: Item {
                                        IconGlyph {
                                            anchors.centerIn: parent
                                            name: "help"
                                            size: 14
                                            color: shortcutsBtn.hovered ? theme.foreground : win.mutedColor
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Resizable divider: Sidebar | Center.
                Rectangle {
                    id: sidebarDivider
                    objectName: "sidebarDivider"
                    property bool dragging: false
                    property real dragStartX: 0
                    property int dragStartWidth: 244
                    property int previewWidth: 244
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    z: 10
                    color: (dragging || sidebarSplitMouse.containsMouse) ? theme.accent : win.dividerColor

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 3
                        height: parent.height
                        color: theme.accent
                        opacity: sidebarDivider.dragging ? 0.85 : (sidebarSplitMouse.containsMouse ? 0.45 : 0)
                    }

                    MouseArea {
                        id: sidebarSplitMouse
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 9
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton
                        cursorShape: Qt.SplitHCursor
                        onPressed: function(mouse) {
                            sidebarDivider.dragStartX = mapToItem(rootItem, mouse.x, 0).x
                            sidebarDivider.dragStartWidth = sidebarPane.width
                            sidebarDivider.previewWidth = sidebarPane.width
                            sidebarDivider.dragging = true
                        }
                        onPositionChanged: function(mouse) {
                            if (!sidebarDivider.dragging)
                                return
                            const dx = mapToItem(rootItem, mouse.x, 0).x - sidebarDivider.dragStartX
                            const sign = win.rightToLeft ? -1 : 1
                            const maxW = Math.min(380, Math.max(176, win.width - win.minCenterPaneWidth - inspectorPane.width - 2))
                            sidebarDivider.previewWidth = Math.max(176, Math.min(maxW, Math.round(sidebarDivider.dragStartWidth + sign * dx)))
                        }
                        onReleased: {
                            if (!sidebarDivider.dragging)
                                return
                            const finalW = sidebarDivider.previewWidth
                            sidebarDivider.dragging = false
                            backend.setColumnWidths(finalW, backend.inspectorWidth)
                        }
                        onCanceled: sidebarDivider.dragging = false
                        onDoubleClicked: {
                            sidebarDivider.dragging = false
                            backend.setColumnWidths(0, backend.inspectorWidth)
                        }
                    }
                }

                // === CENTER PANE (STACKED: HOSTS / CREDENTIALS) ===
                StackLayout {
                    id: centerStack
                    objectName: "centerPane"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: win.minCenterPaneWidth
                    clip: true
                    currentIndex: win.isCredView ? 1 : 0

                    // Page 0: Hosts list.
                    Item {
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: win.ultraCompactCenter ? 10 : 16
                            spacing: 12

                            // Search bar with icon.
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: theme.spacePx(40)
                                radius: Math.min(6, theme.radius)
                                color: win.panelColor
                                border.width: searchField.activeFocus ? 1.5 : 1
                                border.color: searchField.activeFocus ? theme.accent : win.borderColor

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 8
                                    spacing: 8

                                    IconGlyph {
                                        name: "search"
                                        size: 15
                                        color: searchField.activeFocus ? theme.accent : win.mutedColor
                                    }

                                    TextInput {
                                        id: searchField
                                        objectName: "searchField"
                                        Layout.fillWidth: true
                                        color: theme.foreground
                                        selectionColor: win.selectionColor
                                        selectedTextColor: theme.foreground
                                        selectByMouse: true
                                        font.pixelSize: theme.fontPx(12)
                                        verticalAlignment: TextInput.AlignVCenter
                                        clip: true
                                        onTextChanged: backend.setSearchQuery(text)
                                        onAccepted: {
                                            searchField.focus = false
                                            if (win.hasSelection)
                                                backend.connectSelected()
                                        }

                                        Label {
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: parent.width
                                            elide: Text.ElideRight
                                            visible: searchField.text === ""
                                            text: qsTr("Search hosts, users, groups, or credentials…")
                                            font.pixelSize: theme.fontPx(12)
                                            color: win.mutedColor
                                        }
                                    }

                                    Rectangle {
                                        visible: searchField.text === "" && !searchField.activeFocus
                                        implicitWidth: 22
                                        implicitHeight: 20
                                        radius: Math.min(3, theme.radius)
                                        color: win.subtleBg
                                        border.width: 1
                                        border.color: win.borderColor
                                        Label {
                                            anchors.centerIn: parent
                                            text: "/"
                                            font.family: theme.monoFont
                                            font.pixelSize: theme.fontPx(11)
                                            font.bold: true
                                            color: win.mutedColor
                                        }
                                    }

                                    Button {
                                        visible: searchField.text !== ""
                                        flat: true
                                        implicitWidth: 26
                                        implicitHeight: 26
                                        padding: 0
                                        Material.roundedScale: theme.radius
                                        focusPolicy: Qt.NoFocus
                                        Accessible.name: qsTr("Clear search")
                                        ToolTip.visible: hovered
                                        ToolTip.text: qsTr("Clear search")
                                        onClicked: backend.setSearchQuery("")
                                        contentItem: Item {
                                            IconGlyph { anchors.centerIn: parent; name: "x"; size: 13; color: win.mutedColor }
                                        }
                                    }
                                }
                            }

                            // Header + filter, probe, sort, and group actions.
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: win.ultraCompactCenter ? 6 : 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 24
                                    spacing: win.ultraCompactCenter ? 4 : 6

                                    Label {
                                        text: win.activeViewTitle()
                                        font.pixelSize: theme.fontPx(15)
                                        font.bold: true
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 24
                                        Layout.maximumWidth: Math.ceil(implicitWidth) + 2
                                    }

                                    Rectangle {
                                        id: grpActionsPill
                                        visible: win.isSpecificGroup
                                        implicitWidth: 26
                                        implicitHeight: 24
                                        radius: Math.min(4, theme.radius)
                                        color: grpActMouse.containsMouse ? win.hoverBg : win.subtleBg
                                        border.width: 1
                                        border.color: win.borderColor
                                        Accessible.role: Accessible.Button
                                        Accessible.name: qsTr("More actions")

                                        IconGlyph {
                                            anchors.centerIn: parent
                                            name: "more"
                                            size: 12
                                            color: theme.foreground
                                        }
                                        MouseArea {
                                            id: grpActMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: groupContextMenu.openFor(backend.groupFilter, backend.filteredCount, grpActionsPill, 0, grpActionsPill.height + 4)
                                        }
                                    }

                                    Item { Layout.fillWidth: true }
                                }

                                Label {
                                    visible: !win.ultraCompactCenter
                                    text: qsTr("%Ln hosts", "", backend.filteredCount)
                                    font.family: theme.monoFont
                                    font.pixelSize: theme.fontPx(11)
                                    color: win.mutedColor
                                }

                                Button {
                                    id: protoFilterBtn
                                    objectName: "protoFilterButton"
                                    flat: true
                                    readonly property bool hasProto: backend.protocolFilter !== "all"
                                    readonly property bool hasType: backend.deviceTypeFilter !== "all"
                                    readonly property int activeCount: (hasProto ? 1 : 0) + (hasType ? 1 : 0)
                                    readonly property bool filtered: activeCount > 0
                                    readonly property string activeLabel: {
                                        if (activeCount > 1)
                                            return String(activeCount)
                                        if (hasProto)
                                            return backend.protocolFilter === "web" ? "Web" : backend.protocolFilter.toUpperCase()
                                        if (hasType)
                                            return win.deviceTypeName(backend.deviceTypeFilter)
                                        return ""
                                    }
                                    Layout.alignment: Qt.AlignVCenter
                                    implicitWidth: filtered ? (filterBtnRow.implicitWidth + 14) : theme.spacePx(32)
                                    implicitHeight: theme.spacePx(32)
                                    topInset: 0
                                    bottomInset: 0
                                    verticalPadding: 0
                                    leftPadding: 6
                                    rightPadding: 6
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.NoFocus
                                    Accessible.name: qsTr("Filters")
                                    ToolTip.visible: hovered && !protoFilterMenu.opened
                                    ToolTip.text: qsTr("Filters")
                                    onClicked: protoFilterMenu.open()
                                    background: Rectangle {
                                        radius: Math.min(4, theme.radius)
                                        color: protoFilterBtn.filtered
                                            ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, protoFilterBtn.hovered ? 0.22 : 0.14)
                                            : (protoFilterBtn.down ? win.pressedBg : (protoFilterBtn.hovered ? win.hoverBg : "transparent"))
                                        border.width: protoFilterBtn.filtered ? 1 : 0
                                        border.color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.42)
                                    }
                                    contentItem: RowLayout {
                                        id: filterBtnRow
                                        spacing: 5
                                        Item { Layout.fillWidth: !protoFilterBtn.filtered }
                                        IconGlyph {
                                            name: "filter"
                                            size: 13
                                            color: protoFilterBtn.filtered ? theme.accent : theme.foreground
                                        }
                                        Label {
                                            visible: protoFilterBtn.filtered
                                            text: protoFilterBtn.activeLabel
                                            font.pixelSize: theme.fontPx(11)
                                            font.bold: true
                                            color: theme.accent
                                        }
                                        Item { Layout.fillWidth: !protoFilterBtn.filtered }
                                    }

                                    Menu {
                                        id: protoFilterMenu
                                        y: protoFilterBtn.height + 4
                                        x: protoFilterBtn.width - width
                                        width: 210
                                        height: Math.min(implicitHeight, Math.max(220, win.height - 120))
                                        Material.roundedScale: theme.radius

                                        MenuItem {
                                            enabled: false
                                            height: 24
                                            contentItem: Label {
                                                text: qsTr("PROTOCOL")
                                                font.pixelSize: theme.fontPx(9)
                                                font.bold: true
                                                font.letterSpacing: 0.8
                                                color: win.mutedColor
                                                verticalAlignment: Text.AlignBottom
                                            }
                                        }

                                        Repeater {
                                            model: [
                                                { key: "all", label: qsTr("All"), dot: "" },
                                                { key: "ssh", label: "SSH", dot: "ssh" },
                                                { key: "rdp", label: "RDP", dot: "rdp" },
                                                { key: "vnc", label: "VNC", dot: "vnc" },
                                                { key: "web", label: "Web", dot: "web" }
                                            ]
                                            delegate: MenuItem {
                                                required property var modelData
                                                readonly property bool active: backend.protocolFilter === modelData.key
                                                width: parent.width
                                                height: 30
                                                onTriggered: backend.setProtocolFilter(modelData.key)
                                                contentItem: RowLayout {
                                                    spacing: 8
                                                    Item {
                                                        Layout.preferredWidth: 12
                                                        Layout.preferredHeight: 12
                                                        Rectangle {
                                                            visible: modelData.dot !== ""
                                                            anchors.centerIn: parent
                                                            width: 7
                                                            height: 7
                                                            radius: 3.5
                                                            color: modelData.dot !== "" ? win.protoColor(modelData.dot) : "transparent"
                                                        }
                                                    }
                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: modelData.label
                                                        font.pixelSize: theme.fontPx(12)
                                                        font.bold: active
                                                        color: active ? theme.accent : theme.foreground
                                                    }
                                                    IconGlyph {
                                                        visible: active
                                                        name: "check"
                                                        size: 12
                                                        color: theme.accent
                                                    }
                                                }
                                            }
                                        }

                                        MenuSeparator {}

                                        MenuItem {
                                            enabled: false
                                            height: 24
                                            contentItem: Label {
                                                text: qsTr("TYPE")
                                                font.pixelSize: theme.fontPx(9)
                                                font.bold: true
                                                font.letterSpacing: 0.8
                                                color: win.mutedColor
                                                verticalAlignment: Text.AlignBottom
                                            }
                                        }

                                        Repeater {
                                            model: [
                                                { key: "all", label: qsTr("All"), icon: "" },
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
                                            delegate: MenuItem {
                                                required property var modelData
                                                readonly property bool active: backend.deviceTypeFilter === modelData.key
                                                width: parent.width
                                                height: 30
                                                onTriggered: backend.setDeviceTypeFilter(modelData.key)
                                                contentItem: RowLayout {
                                                    spacing: 8
                                                    Item {
                                                        Layout.preferredWidth: 12
                                                        Layout.preferredHeight: 12
                                                        IconGlyph {
                                                            visible: modelData.icon !== ""
                                                            anchors.centerIn: parent
                                                            name: modelData.icon
                                                            size: 12
                                                            color: active ? theme.accent : win.mutedColor
                                                        }
                                                    }
                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: modelData.label
                                                        font.pixelSize: theme.fontPx(12)
                                                        font.bold: active
                                                        color: active ? theme.accent : theme.foreground
                                                    }
                                                    IconGlyph {
                                                        visible: active
                                                        name: "check"
                                                        size: 12
                                                        color: theme.accent
                                                    }
                                                }
                                            }
                                        }

                                        MenuSeparator { visible: protoFilterBtn.filtered; height: protoFilterBtn.filtered ? implicitHeight : 0 }

                                        MenuItem {
                                            visible: protoFilterBtn.filtered
                                            width: parent.width
                                            height: protoFilterBtn.filtered ? 30 : 0
                                            onTriggered: {
                                                backend.setProtocolFilter("all")
                                                backend.setDeviceTypeFilter("all")
                                            }
                                            contentItem: RowLayout {
                                                spacing: 8
                                                IconGlyph { name: "x"; size: 12; color: win.mutedColor }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Clear filters")
                                                    font.pixelSize: theme.fontPx(12)
                                                    color: win.mutedColor
                                                }
                                            }
                                        }
                                    }
                                }

                                Button {
                                    id: checkVisibleBtn
                                    flat: true
                                    Layout.alignment: Qt.AlignVCenter
                                    implicitWidth: checkBtnRow.implicitWidth + (win.ultraCompactCenter ? 12 : 16)
                                    implicitHeight: theme.spacePx(32)
                                    topInset: 0
                                    bottomInset: 0
                                    verticalPadding: 0
                                    leftPadding: win.ultraCompactCenter ? 6 : 8
                                    rightPadding: win.ultraCompactCenter ? 6 : 8
                                    enabled: backend.filteredCount > 0 && !backend.probing
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.NoFocus
                                    Accessible.name: backend.probing ? qsTr("Checking…") : qsTr("Check")
                                    ToolTip.visible: win.ultraCompactCenter && hovered
                                    ToolTip.text: backend.probing ? qsTr("Checking…") : qsTr("Check")
                                    onClicked: backend.probeVisible()
                                    background: Rectangle {
                                        radius: Math.min(4, theme.radius)
                                        color: checkVisibleBtn.down ? win.pressedBg : (checkVisibleBtn.hovered ? win.hoverBg : "transparent")
                                    }
                                    contentItem: RowLayout {
                                        id: checkBtnRow
                                        spacing: 5
                                        IconGlyph { name: "activity"; size: 13; color: backend.probing ? theme.accent : theme.foreground }
                                        Label {
                                            visible: !win.ultraCompactCenter
                                            text: backend.probing ? qsTr("Checking…") : qsTr("Check")
                                            font.pixelSize: theme.fontPx(11)
                                            color: theme.foreground
                                        }
                                    }
                                }

                                ComboBox {
                                    objectName: "sortCombo"
                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.preferredWidth: win.ultraCompactCenter ? 96 : 108
                                    Layout.preferredHeight: theme.spacePx(32)
                                    font.pixelSize: theme.fontPx(11)
                                    topPadding: 4
                                    bottomPadding: 4
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.NoFocus
                                    textRole: "text"
                                    valueRole: "value"
                                    currentIndex: Math.max(0, ["name", "recent", "protocol", "group"].indexOf(backend.sortMode))
                                    model: [
                                        { text: qsTr("Name"), value: "name" },
                                        { text: qsTr("Recent"), value: "recent" },
                                        { text: qsTr("Protocol"), value: "protocol" },
                                        { text: qsTr("Group"), value: "group" }
                                    ]
                                    onActivated: backend.setSortMode(currentValue)
                                }
                            }

                            // Conflict / read-only / missing banner for shared or protected workspaces.
                            Rectangle {
                                id: workspaceStateBanner
                                objectName: "workspaceStateBanner"
                                Layout.fillWidth: true
                                visible: backend.workspaceConflict || backend.activeWorkspaceMissing || backend.activeWorkspaceReadOnly
                                implicitHeight: bannerRow.implicitHeight + 14
                                radius: Math.min(6, theme.radius)
                                color: (backend.workspaceConflict || backend.activeWorkspaceMissing)
                                    ? Qt.rgba(win.warnColor.r, win.warnColor.g, win.warnColor.b, 0.14)
                                    : win.subtleBg
                                border.width: 1
                                border.color: (backend.workspaceConflict || backend.activeWorkspaceMissing)
                                    ? Qt.rgba(win.warnColor.r, win.warnColor.g, win.warnColor.b, 0.45)
                                    : win.borderColor

                                RowLayout {
                                    id: bannerRow
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 8
                                    spacing: 8

                                    IconGlyph {
                                        name: backend.workspaceConflict || backend.activeWorkspaceMissing ? "alert" : "lock"
                                        size: 13
                                        color: (backend.workspaceConflict || backend.activeWorkspaceMissing) ? win.warnColor : win.mutedColor
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        font.pixelSize: theme.fontPx(11)
                                        color: theme.foreground
                                        wrapMode: Text.Wrap
                                        text: backend.activeWorkspaceMissing
                                            ? qsTr("Shared workspace file is currently unavailable.")
                                            : (backend.workspaceConflict
                                               ? qsTr("Workspace file changed on disk. Reload or save a copy.")
                                               : qsTr("Read-only workspace — hosts and groups cannot be modified."))
                                    }

                                    Button {
                                        visible: backend.workspaceConflict || backend.activeWorkspaceMissing
                                        flat: true
                                        implicitHeight: 26
                                        leftPadding: 8
                                        rightPadding: 8
                                        text: qsTr("Reload")
                                        onClicked: backend.reloadActiveWorkspace()
                                        contentItem: Label {
                                            text: parent.text
                                            font.pixelSize: theme.fontPx(11)
                                            font.bold: true
                                            color: theme.accent
                                        }
                                    }

                                    Button {
                                        visible: backend.workspaceConflict
                                        flat: true
                                        implicitHeight: 26
                                        leftPadding: 8
                                        rightPadding: 8
                                        text: qsTr("Save copy…")
                                        onClicked: backend.openSaveCopyPicker()
                                        contentItem: Label {
                                            text: parent.text
                                            font.pixelSize: theme.fontPx(11)
                                            color: theme.foreground
                                        }
                                    }
                                }
                            }

                            // Host rows (flat list or collapsible accordion sections).
                            Item {
                                Layout.fillWidth: true
                                Layout.fillHeight: true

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
                                                : (sectionMouse.containsMouse ? win.hoverBg : win.subtleBg)
                                            border.width: sectionDrop.containsDrag ? 1 : 0
                                            border.color: theme.accent

                                            DropArea {
                                                id: sectionDrop
                                                anchors.fill: parent
                                                enabled: rowDelegate.modelData.sectionKind === "group"
                                                onDropped: function(drop) {
                                                    if (drop.source === hostDragProxy && hostDragProxy.hostId !== "")
                                                        backend.moveConnectionToGroup(hostDragProxy.hostId, rowDelegate.modelData.groupPath || "")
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
                                                            groupContextMenu.openFor(rowDelegate.modelData.groupPath, rowDelegate.modelData.count || 0, sectionBox, mouse.x, mouse.y)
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
                                                    color: win.mutedColor
                                                }

                                                IconGlyph {
                                                    visible: rowDelegate.modelData.sectionKind === "group"
                                                    name: (rowDelegate.modelData.groupDeviceType || "") !== ""
                                                        ? win.deviceIcon(rowDelegate.modelData.groupDeviceType)
                                                        : "folder"
                                                    size: 12
                                                    color: (rowDelegate.modelData.groupPath || "") === "" ? win.mutedColor : theme.accent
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
                                                    color: win.panelColor
                                                    border.width: 1
                                                    border.color: win.dividerColor

                                                    RowLayout {
                                                        id: secCountRow
                                                        anchors.centerIn: parent
                                                        spacing: 4
                                                        Rectangle {
                                                            visible: (rowDelegate.modelData.onlineCount || 0) > 0
                                                            Layout.preferredWidth: 5
                                                            Layout.preferredHeight: 5
                                                            radius: 2.5
                                                            color: win.okColor
                                                        }
                                                        Label {
                                                            text: (!win.ultraCompactCenter && (rowDelegate.modelData.onlineCount || 0) > 0)
                                                                ? ((rowDelegate.modelData.onlineCount || 0) + "/" + (rowDelegate.modelData.count || 0))
                                                                : String(rowDelegate.modelData.count || 0)
                                                            font.family: theme.monoFont
                                                            font.pixelSize: theme.fontPx(10)
                                                            font.bold: true
                                                            color: win.mutedColor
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
                                                ? win.selectionColor
                                                : (rowMouse.containsMouse ? win.hoverBg : "transparent")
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
                                                anchors.leftMargin: win.ultraCompactCenter ? 16 : 22
                                                anchors.rightMargin: 28
                                                hoverEnabled: true
                                                onClicked: backend.setSelectedId(rowDelegate.modelData.id)
                                                onDoubleClicked: backend.connectById(rowDelegate.modelData.id)
                                            }

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: win.ultraCompactCenter ? 6 : 8
                                                anchors.rightMargin: win.ultraCompactCenter ? 8 : 10
                                                spacing: win.ultraCompactCenter ? 6 : 8
                                                z: 1

                                                Item {
                                                    Layout.alignment: Qt.AlignVCenter
                                                    Layout.preferredWidth: win.ultraCompactCenter ? 10 : 12
                                                    Layout.preferredHeight: 28
                                                    z: 2
                                                    IconGlyph {
                                                        anchors.centerIn: parent
                                                        name: "grip"
                                                        size: 11
                                                        color: win.mutedColor
                                                        opacity: hostRowHover.hovered ? 0.7 : 0.0
                                                    }
                                                    MouseArea {
                                                        anchors.fill: parent
                                                        preventStealing: true
                                                        cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                                                        drag.target: hostDragProxy
                                                        onPressed: function(mouse) {
                                                            hostDragProxy.hostId = rowDelegate.modelData.id
                                                            hostDragProxy.hostName = rowDelegate.modelData.name
                                                            const p = mapToItem(rootItem, mouse.x, mouse.y)
                                                            hostDragProxy.x = p.x - hostDragProxy.width / 2
                                                            hostDragProxy.y = p.y - hostDragProxy.height / 2
                                                            hostDragProxy.Drag.active = true
                                                        }
                                                        onReleased: {
                                                            hostDragProxy.Drag.drop()
                                                            hostDragProxy.Drag.active = false
                                                        }
                                                    }
                                                }

                                                // Fixed slot for device type icon (empty when unidentified, never guessing).
                                                Item {
                                                    Layout.alignment: Qt.AlignVCenter
                                                    Layout.preferredWidth: win.ultraCompactCenter ? 18 : 20
                                                    Layout.preferredHeight: 20
                                                    IconGlyph {
                                                        anchors.centerIn: parent
                                                        visible: !!(rowDelegate.modelData.effectiveDeviceType)
                                                        name: win.deviceIcon(rowDelegate.modelData.effectiveDeviceType || "")
                                                        size: win.ultraCompactCenter ? 13 : 15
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
                                                            color: win.dangerColor
                                                        }

                                                        IconGlyph {
                                                            id: credBadgeIcon
                                                            Layout.alignment: Qt.AlignVCenter
                                                            visible: rowDelegate.res.sourceKind !== "none" && rowDelegate.res.sourceKind !== "missing"
                                                            name: rowDelegate.res.hasKeyringPassword ? "lock" : "key"
                                                            size: 10
                                                            color: win.mutedColor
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
                                                        color: win.mutedColor
                                                        elide: Text.ElideRight
                                                    }
                                                }

                                                Label {
                                                    Layout.alignment: Qt.AlignVCenter
                                                    Layout.maximumWidth: 130
                                                    visible: !win.compactCenter && (rowDelegate.modelData.group || "") !== "" && backend.groupFilter !== rowDelegate.modelData.group && backend.sortMode !== "group"
                                                    text: rowDelegate.modelData.group || ""
                                                    font.pixelSize: theme.fontPx(10)
                                                    verticalAlignment: Text.AlignVCenter
                                                    horizontalAlignment: Text.AlignRight
                                                    color: Qt.rgba(win.mutedColor.r, win.mutedColor.g, win.mutedColor.b, 0.78)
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
                                                            ? Qt.rgba(win.okColor.r, win.okColor.g, win.okColor.b, 0.2)
                                                            : (rowDelegate.modelData.probeState === "offline"
                                                               ? Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.16)
                                                               : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16))

                                                        Rectangle {
                                                            visible: rowDelegate.modelData.probeState === "online" || rowDelegate.modelData.probeState === "checking"
                                                            anchors.centerIn: parent
                                                            width: 6
                                                            height: 6
                                                            radius: 3
                                                            color: win.probeColor(rowDelegate.modelData.probeState)
                                                        }

                                                        IconGlyph {
                                                            visible: rowDelegate.modelData.probeState === "offline"
                                                            anchors.centerIn: parent
                                                            name: "wifi-off"
                                                            size: 10
                                                            color: win.dangerColor
                                                        }

                                                        HoverHandler { id: statusDotHover }
                                                        ToolTip.visible: statusDotHover.hovered
                                                        ToolTip.text: win.probeLabel(rowDelegate.modelData)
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
                                                        color: rowDelegate.modelData.favorite ? theme.accent : win.mutedColor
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
                                    readonly property bool emptyFolder: backend.totalCount > 0 && win.isSpecificGroup
                                        && backend.searchQuery === "" && backend.protocolFilter === "all"
                                        && backend.deviceTypeFilter === "all"

                                    IconGlyph {
                                        Layout.alignment: Qt.AlignHCenter
                                        name: emptyStateCol.emptyFolder ? "folder" : "server"
                                        size: 30
                                        color: win.mutedColor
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
                                        color: win.mutedColor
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
                                            onClicked: connectionDialog.openNew(backend.groupFilter)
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
                                            onClicked: groupDialog.openCreate(backend.groupFilter, true)
                                        }
                                        Button {
                                            visible: backend.totalCount === 0
                                            text: qsTr("Import…")
                                            Material.roundedScale: theme.radius
                                            focusPolicy: Qt.NoFocus
                                            onClicked: importExportPopup.openImport()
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
                        }
                    }

                    // Page 1: Centralized Credentials list.
                    Item {
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: win.ultraCompactCenter ? 10 : 16
                            spacing: 12

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: theme.spacePx(40)
                                radius: Math.min(6, theme.radius)
                                color: win.panelColor
                                border.width: credSearchField.activeFocus ? 1.5 : 1
                                border.color: credSearchField.activeFocus ? theme.accent : win.borderColor

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 8
                                    spacing: 8

                                    IconGlyph {
                                        name: "search"
                                        size: 15
                                        color: credSearchField.activeFocus ? theme.accent : win.mutedColor
                                    }
                                    TextInput {
                                        id: credSearchField
                                        Layout.fillWidth: true
                                        color: theme.foreground
                                        selectionColor: win.selectionColor
                                        selectedTextColor: theme.foreground
                                        selectByMouse: true
                                        font.pixelSize: theme.fontPx(12)
                                        verticalAlignment: TextInput.AlignVCenter
                                        clip: true
                                        onTextChanged: backend.setCredentialSearchQuery(text)
                                        onAccepted: credSearchField.focus = false

                                        Label {
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: parent.width
                                            elide: Text.ElideRight
                                            visible: credSearchField.text === ""
                                            text: qsTr("Search credentials…")
                                            font.pixelSize: theme.fontPx(12)
                                            color: win.mutedColor
                                        }
                                    }

                                    Rectangle {
                                        visible: credSearchField.text === "" && !credSearchField.activeFocus
                                        implicitWidth: 22
                                        implicitHeight: 20
                                        radius: Math.min(3, theme.radius)
                                        color: win.subtleBg
                                        border.width: 1
                                        border.color: win.borderColor
                                        Label {
                                            anchors.centerIn: parent
                                            text: "/"
                                            font.family: theme.monoFont
                                            font.pixelSize: theme.fontPx(11)
                                            font.bold: true
                                            color: win.mutedColor
                                        }
                                    }

                                    Button {
                                        visible: credSearchField.text !== ""
                                        flat: true
                                        implicitWidth: 26
                                        implicitHeight: 26
                                        padding: 0
                                        Material.roundedScale: theme.radius
                                        focusPolicy: Qt.NoFocus
                                        Accessible.name: qsTr("Clear search")
                                        ToolTip.visible: hovered
                                        ToolTip.text: qsTr("Clear search")
                                        onClicked: backend.setCredentialSearchQuery("")
                                        contentItem: Item {
                                            IconGlyph { anchors.centerIn: parent; name: "x"; size: 13; color: win.mutedColor }
                                        }
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Credentials")
                                    font.pixelSize: theme.fontPx(15)
                                    font.bold: true
                                }
                                Label {
                                    text: qsTr("%Ln credentials", "", backend.credentials.length)
                                    font.family: theme.monoFont
                                    font.pixelSize: theme.fontPx(11)
                                    color: win.mutedColor
                                }
                            }

                            Item {
                                Layout.fillWidth: true
                                Layout.fillHeight: true

                                ListView {
                                    id: credListView
                                    objectName: "credentialsList"
                                    anchors.fill: parent
                                    clip: true
                                    spacing: 2
                                    model: backend.credentials
                                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                                    delegate: Rectangle {
                                        required property var modelData
                                        readonly property bool selectedRow: modelData.id === backend.selectedCredentialId
                                        width: ListView.view.width
                                        height: Math.max(theme.spacePx(46), credRowCol.implicitHeight + 10)
                                        radius: Math.min(6, theme.radius)
                                        color: selectedRow
                                            ? win.selectionColor
                                            : (cRowMouse.containsMouse ? win.hoverBg : "transparent")
                                        border.width: 0

                                        Rectangle {
                                            visible: selectedRow
                                            width: 3
                                            height: Math.min(22, parent.height - 14)
                                            radius: Math.min(2, theme.radius)
                                            color: theme.accent
                                            anchors.left: parent.left
                                            anchors.leftMargin: 2
                                            anchors.verticalCenter: parent.verticalCenter
                                        }

                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.leftMargin: 12
                                            anchors.rightMargin: 10
                                            spacing: 10

                                            ProtocolBadge {
                                                protocol: modelData.kind
                                                compact: true
                                            }

                                            ColumnLayout {
                                                id: credRowCol
                                                Layout.fillWidth: true
                                                Layout.minimumWidth: 24
                                                spacing: 1

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 5
                                                    TextMetrics {
                                                        id: credNameMetrics
                                                        font: credNameLabel.font
                                                        text: credNameLabel.text
                                                    }
                                                    Label {
                                                        id: credNameLabel
                                                        text: modelData.name
                                                        font.pixelSize: theme.fontPx(12)
                                                        font.weight: selectedRow ? Font.Bold : Font.DemiBold
                                                        elide: Text.ElideRight
                                                        Layout.fillWidth: true
                                                        Layout.minimumWidth: 24
                                                        Layout.maximumWidth: Math.ceil(credNameMetrics.advanceWidth) + 4
                                                    }
                                                    IconGlyph {
                                                        visible: !!modelData.hasKeyringPassword
                                                        name: "lock"
                                                        size: 10
                                                        color: theme.accent
                                                    }
                                                    Label {
                                                        visible: !!modelData.isWorkspaceDefault
                                                        text: qsTr("Default")
                                                        font.pixelSize: theme.fontPx(10)
                                                        font.bold: true
                                                        color: theme.accent
                                                    }
                                                    Item { Layout.fillWidth: true }
                                                }

                                                Label {
                                                    Layout.fillWidth: true
                                                    Layout.minimumWidth: 24
                                                    text: modelData.summary
                                                    font.family: theme.monoFont
                                                    font.pixelSize: theme.fontPx(10)
                                                    color: win.mutedColor
                                                    elide: Text.ElideRight
                                                }
                                            }

                                            Rectangle {
                                                implicitWidth: useLbl.implicitWidth + 10
                                                implicitHeight: theme.spacePx(18)
                                                radius: Math.min(4, theme.radius)
                                                color: win.subtleBg
                                                Label {
                                                    id: useLbl
                                                    anchors.centerIn: parent
                                                    font.family: theme.monoFont
                                                    font.pixelSize: theme.fontPx(10)
                                                    color: win.mutedColor
                                                    text: qsTr("%Ln hosts", "", modelData.resolvedHostCount)
                                                }
                                            }
                                        }

                                        MouseArea {
                                            cursorShape: Qt.PointingHandCursor
                                            id: cRowMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            onClicked: backend.setSelectedCredentialId(modelData.id)
                                            onDoubleClicked: credentialDialog.openEdit(modelData)
                                        }
                                    }
                                }

                                ColumnLayout {
                                    anchors.centerIn: parent
                                    visible: backend.credentials.length === 0
                                    spacing: 12
                                    width: Math.min(340, parent.width - 32)

                                    IconGlyph {
                                        Layout.alignment: Qt.AlignHCenter
                                        name: "key"
size: 28
                                        color: win.mutedColor
                                        strokeWidth: 1.5
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("No credentials yet")
                                        font.pixelSize: theme.fontPx(15)
                                        font.bold: true
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        wrapMode: Text.Wrap
                                        color: win.mutedColor
                                        font.pixelSize: theme.fontPx(12)
                                        text: qsTr("Create reusable SSH keys or keyring-backed accounts and share them across hosts and groups.")
                                    }
                                    Button {
                                        id: emptyCredBtn
                                        Layout.alignment: Qt.AlignHCenter
                                        text: qsTr("New credential")
                                        implicitHeight: 38
                                        topInset: 0
                                        bottomInset: 0
                                        verticalPadding: 0
                                        leftPadding: 18
                                        rightPadding: 18
                                        Material.roundedScale: theme.radius
                                        focusPolicy: Qt.NoFocus
                                        onClicked: credentialDialog.openNew()
                                        background: Rectangle {
                                            color: theme.accent
                                            radius: Math.min(6, theme.radius)
                                            opacity: emptyCredBtn.down ? 0.84 : (emptyCredBtn.hovered ? 0.92 : 1.0)
                                        }
                                        contentItem: Label {
                                            text: emptyCredBtn.text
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

                // Resizable divider: Center | Inspector.
                Rectangle {
                    id: inspectorDivider
                    objectName: "inspectorDivider"
                    property bool dragging: false
                    property real dragStartX: 0
                    property int dragStartWidth: 336
                    property int previewWidth: 336
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    z: 10
                    color: (dragging || inspectorSplitMouse.containsMouse) ? theme.accent : win.dividerColor

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 3
                        height: parent.height
                        color: theme.accent
                        opacity: inspectorDivider.dragging ? 0.85 : (inspectorSplitMouse.containsMouse ? 0.45 : 0)
                    }

                    MouseArea {
                        id: inspectorSplitMouse
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 9
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton
                        cursorShape: Qt.SplitHCursor
                        onPressed: function(mouse) {
                            inspectorDivider.dragStartX = mapToItem(rootItem, mouse.x, 0).x
                            inspectorDivider.dragStartWidth = inspectorPane.width
                            inspectorDivider.previewWidth = inspectorPane.width
                            inspectorDivider.dragging = true
                        }
                        onPositionChanged: function(mouse) {
                            if (!inspectorDivider.dragging)
                                return
                            const dx = mapToItem(rootItem, mouse.x, 0).x - inspectorDivider.dragStartX
                            const sign = win.rightToLeft ? 1 : -1
                            const maxW = Math.min(520, Math.max(228, win.width - win.minCenterPaneWidth - sidebarPane.width - 2))
                            inspectorDivider.previewWidth = Math.max(228, Math.min(maxW, Math.round(inspectorDivider.dragStartWidth + sign * dx)))
                        }
                        onReleased: {
                            if (!inspectorDivider.dragging)
                                return
                            const finalW = inspectorDivider.previewWidth
                            inspectorDivider.dragging = false
                            backend.setColumnWidths(backend.sidebarWidth, finalW)
                        }
                        onCanceled: inspectorDivider.dragging = false
                        onDoubleClicked: {
                            inspectorDivider.dragging = false
                            backend.setColumnWidths(backend.sidebarWidth, 0)
                        }
                    }
                }

                // === RIGHT INSPECTOR PANE ===
                Rectangle {
                    id: inspectorPane
                    objectName: "inspectorPane"
                    Layout.preferredWidth: win.effectiveInspectorWidth
                    Layout.fillHeight: true
                    color: win.panelColor

                    StackLayout {
                        anchors.fill: parent
                        anchors.margins: win.compactInspector ? 12 : 20
                        currentIndex: win.isCredView ? 1 : 0

                        // Inspector 0: Host detail.
                        Item {
                            Label {
                                anchors.centerIn: parent
                                visible: !win.hasSelection
                                text: qsTr("Select a host")
                                color: win.mutedColor
                            }

                            Flickable {
                                anchors.fill: parent
                                visible: win.hasSelection
                                contentHeight: detailCol.implicitHeight
                                clip: true
                                boundsBehavior: Flickable.StopAtBounds

                                ColumnLayout {
                                    id: detailCol
                                    width: parent.width
                                    spacing: 14

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 8

                                        ProtocolBadge { protocol: win.selected.protocol || "ssh" }

                                        Rectangle {
                                            Layout.fillWidth: true
                                            implicitHeight: theme.spacePx(24)
                                            radius: Math.min(4, theme.radius)
                                            color: inspGrpMouse.containsMouse ? win.hoverBg : "transparent"

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                anchors.rightMargin: 6
                                                spacing: 5
                                                IconGlyph {
                                                    name: "folder"
                                                    size: 11
                                                    color: win.selected.group ? theme.accent : win.mutedColor
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: win.selected.group || qsTr("Ungrouped")
                                                    font.pixelSize: theme.fontPx(11)
                                                    color: win.mutedColor
                                                    elide: Text.ElideRight
                                                }
                                            }
                                            MouseArea {
                                                id: inspGrpMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: folderPickerDialog.openForHost(win.selected.id, win.selected.name, win.selected.group)
                                            }
                                        }

                                        Button {
                                            flat: true
                                            implicitWidth: 30
                                            implicitHeight: 30
                                            padding: 0
                                            Material.roundedScale: theme.radius
                                            focusPolicy: Qt.NoFocus
                                            Accessible.name: qsTr("Toggle favorite")
                                            ToolTip.visible: hovered
                                            ToolTip.text: qsTr("Toggle favorite")
                                            onClicked: backend.toggleFavorite(win.selected.id)
                                            contentItem: Item {
                                                IconGlyph {
                                                    anchors.centerIn: parent
                                                    name: win.selected.favorite ? "star-filled" : "star"
                                                    size: 15
                                                    color: win.selected.favorite ? theme.accent : win.mutedColor
                                                }
                                            }
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4

                                        Label {
                                            objectName: "detailName"
                                            Layout.fillWidth: true
                                            text: win.selected.name || ""
                                            font.pixelSize: theme.fontPx(18)
                                            font.bold: true
                                            wrapMode: Text.Wrap
                                        }
                                        TextEdit {
                                            Layout.fillWidth: true
                                            readOnly: true
                                            selectByMouse: true
                                            activeFocusOnTab: false
                                            text: win.selected.displayTarget || ""
                                            font.family: theme.monoFont
                                            font.pixelSize: theme.fontPx(12)
                                            color: win.mutedColor
                                            selectionColor: win.selectionColor
                                            selectedTextColor: theme.foreground
                                            wrapMode: TextEdit.WrapAnywhere
                                        }
                                    }

                                    Button {
                                        id: connectBtn
                                        objectName: "connectButton"
                                        Layout.fillWidth: true
                                        implicitHeight: 40
                                        topInset: 0
                                        bottomInset: 0
                                        verticalPadding: 0
                                        enabled: !backend.launching
                                        Material.roundedScale: theme.radius
                                        focusPolicy: Qt.NoFocus
                                        onClicked: backend.connectSelected()
                                        background: Rectangle {
                                            color: theme.accent
                                            radius: Math.min(6, theme.radius)
                                            opacity: !connectBtn.enabled ? 0.45 : (connectBtn.down ? 0.84 : (connectBtn.hovered ? 0.92 : 1.0))
                                        }
                                        contentItem: RowLayout {
                                            spacing: 8
                                            Item { Layout.fillWidth: true }
                                            IconGlyph {
                                                name: backend.launching ? "activity" : "play"
                                                size: 13
                                                color: theme.accentForeground
                                                Layout.alignment: Qt.AlignVCenter
                                            }
                                            Label {
                                                text: backend.launching ? qsTr("Checking…") : qsTr("Connect")
                                                font.pixelSize: theme.fontPx(12)
                                                font.bold: true
                                                color: theme.accentForeground
                                                verticalAlignment: Text.AlignVCenter
                                                Layout.alignment: Qt.AlignVCenter
                                            }
                                            Item { Layout.fillWidth: true }
                                        }
                                    }

                                    Rectangle {
                                        objectName: "inspectorMissingToolBanner"
                                        visible: win.hasSelection && backend.availableTools[win.selected.protocol || "ssh"] === false
                                        Layout.fillWidth: true
                                        implicitHeight: toolWarnCol.implicitHeight + 24
                                        radius: Math.min(6, theme.radius)
                                        color: Qt.rgba(win.warnColor.r, win.warnColor.g, win.warnColor.b, theme.light ? 0.08 : 0.12)
                                        border.width: 1
                                        border.color: Qt.rgba(win.warnColor.r, win.warnColor.g, win.warnColor.b, theme.light ? 0.28 : 0.36)

                                        ColumnLayout {
                                            id: toolWarnCol
                                            anchors.fill: parent
                                            anchors.margins: 12
                                            spacing: 10

                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 9
                                                IconGlyph {
                                                    name: "alert"
                                                    size: 15
                                                    color: win.warnColor
                                                    Layout.alignment: Qt.AlignVCenter
                                                }
                                                ColumnLayout {
                                                    Layout.fillWidth: true
                                                    Layout.alignment: Qt.AlignVCenter
                                                    spacing: 2
                                                    Label {
                                                        Layout.fillWidth: true
                                                        wrapMode: Text.Wrap
                                                        font.pixelSize: theme.fontPx(12)
                                                        font.bold: true
                                                        color: theme.foreground
                                                        text: win.missingClientTitle(win.selected.protocol || "")
                                                    }
                                                    Label {
                                                        Layout.fillWidth: true
                                                        wrapMode: Text.Wrap
                                                        font.pixelSize: theme.fontPx(11)
                                                        color: win.mutedColor
                                                        text: win.missingClientDetail(win.selected.protocol || "")
                                                    }
                                                }
                                            }

                                            Button {
                                                id: inspectorInstallBtn
                                                objectName: "inspectorInstallButton"
                                                visible: backend.installPackageForProtocol(win.selected.protocol || "") !== ""
                                                Layout.fillWidth: true
                                                implicitHeight: 32
                                                topInset: 0
                                                bottomInset: 0
                                                verticalPadding: 0
                                                leftPadding: 12
                                                rightPadding: 12
                                                Material.roundedScale: theme.radius
                                                focusPolicy: Qt.NoFocus
                                                onClicked: backend.installClientForProtocol(win.selected.protocol || "")
                                                background: Rectangle {
                                                    radius: Math.min(4, theme.radius)
                                                    color: inspectorInstallBtn.down
                                                        ? Qt.rgba(win.warnColor.r, win.warnColor.g, win.warnColor.b, theme.light ? 0.28 : 0.34)
                                                        : (inspectorInstallBtn.hovered
                                                           ? Qt.rgba(win.warnColor.r, win.warnColor.g, win.warnColor.b, theme.light ? 0.22 : 0.28)
                                                           : Qt.rgba(win.warnColor.r, win.warnColor.g, win.warnColor.b, theme.light ? 0.16 : 0.20))
                                                }
                                                contentItem: RowLayout {
                                                    spacing: 6
                                                    Item { Layout.fillWidth: true }
                                                    IconGlyph {
                                                        name: "download"
                                                        size: 13
                                                        color: win.warnColor
                                                        Layout.alignment: Qt.AlignVCenter
                                                    }
                                                    Label {
                                                        text: qsTr("Install %1").arg(backend.installPackageForProtocol(win.selected.protocol || ""))
                                                        font.pixelSize: theme.fontPx(12)
                                                        font.bold: true
                                                        color: theme.foreground
                                                        verticalAlignment: Text.AlignVCenter
                                                        Layout.alignment: Qt.AlignVCenter
                                                    }
                                                    Item { Layout.fillWidth: true }
                                                }
                                            }
                                        }
                                    }

                                    // Clean single-row action strip.
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 4

                                        Button {
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 34
                                            Layout.alignment: Qt.AlignVCenter
                                            implicitWidth: editRow.implicitWidth + 12
                                            implicitHeight: 34
                                            topInset: 0
                                            bottomInset: 0
                                            verticalPadding: 0
                                            flat: true
                                            leftPadding: 4
                                            rightPadding: 4
                                            Material.roundedScale: theme.radius
                                            focusPolicy: Qt.NoFocus
                                            Accessible.name: qsTr("Edit")
                                            ToolTip.visible: win.compactInspector && hovered
                                            ToolTip.text: qsTr("Edit")
                                            onClicked: connectionDialog.openEdit(win.selected)
                                            contentItem: RowLayout {
                                                id: editRow
                                                spacing: 4
                                                Item { Layout.fillWidth: true }
                                                IconGlyph { name: "edit"; size: 13; color: theme.foreground }
                                                Label { visible: !win.compactInspector; text: qsTr("Edit"); font.pixelSize: theme.fontPx(12); color: theme.foreground }
                                                Item { Layout.fillWidth: true }
                                            }
                                        }
                                        Button {
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 34
                                            Layout.alignment: Qt.AlignVCenter
                                            implicitWidth: chkRow.implicitWidth + 12
                                            implicitHeight: 34
                                            topInset: 0
                                            bottomInset: 0
                                            verticalPadding: 0
                                            flat: true
                                            leftPadding: 4
                                            rightPadding: 4
                                            Material.roundedScale: theme.radius
                                            focusPolicy: Qt.NoFocus
                                            Accessible.name: qsTr("Check")
                                            ToolTip.visible: win.compactInspector && hovered
                                            ToolTip.text: qsTr("Check")
                                            onClicked: backend.probeSelected()
                                            contentItem: RowLayout {
                                                id: chkRow
                                                spacing: 4
                                                Item { Layout.fillWidth: true }
                                                IconGlyph { name: "activity"; size: 13; color: theme.foreground }
                                                Label { visible: !win.compactInspector; text: qsTr("Check"); font.pixelSize: theme.fontPx(12); color: theme.foreground }
                                                Item { Layout.fillWidth: true }
                                            }
                                        }
                                        Button {
                                            id: moreBtn
                                            objectName: "moreButton"
                                            Layout.alignment: Qt.AlignVCenter
                                            Layout.preferredWidth: 34
                                            Layout.minimumWidth: 34
                                            implicitWidth: 34
                                            implicitHeight: 34
                                            topInset: 0
                                            bottomInset: 0
                                            padding: 0
                                            flat: true
                                            Material.roundedScale: theme.radius
                                            focusPolicy: Qt.NoFocus
                                            Accessible.name: qsTr("More actions")
                                            ToolTip.visible: hovered
                                            ToolTip.text: qsTr("More actions")
                                            onClicked: hostMoreMenu.opened ? hostMoreMenu.close() : hostMoreMenu.open()
                                            contentItem: Item {
                                                IconGlyph { anchors.centerIn: parent; name: "more"; size: 14; color: theme.foreground }
                                            }
                                            Menu {
                                                id: hostMoreMenu
                                                objectName: "hostMoreMenu"
                                                width: 212
                                                x: win.rightToLeft ? 0 : (moreBtn.width - width)
                                                y: moreBtn.height + 4
                                                padding: 4
                                                modal: true
                                                focus: true
                                                background: Rectangle {
                                                    implicitWidth: 212
                                                    color: theme.background
                                                    border.color: win.borderColor
                                                    border.width: 1
                                                    radius: Math.min(6, theme.radius)
                                                }
                                                MenuItem {
                                                    id: rdpAsMenuItem
                                                    visible: win.selected.protocol === "rdp"
                                                    implicitHeight: visible ? 36 : 0
                                                    height: visible ? 36 : 0
                                                    leftPadding: 10
                                                    rightPadding: 10
                                                    text: qsTr("Connect as…")
                                                    onTriggered: backend.connectRdpPrompted(win.selected.id)
                                                    contentItem: RowLayout {
                                                        spacing: 8
                                                        LayoutMirroring.enabled: win.rightToLeft
                                                        LayoutMirroring.childrenInherit: true
                                                        IconGlyph { name: "user"; size: 13; color: theme.foreground }
                                                        Label {
                                                            Layout.fillWidth: true
                                                            text: rdpAsMenuItem.text
                                                            font.pixelSize: theme.fontPx(12)
                                                            color: theme.foreground
                                                        }
                                                    }
                                                }
                                                MenuItem {
                                                    id: moveMenuItem
                                                    implicitHeight: 36
                                                    leftPadding: 10
                                                    rightPadding: 10
                                                    text: qsTr("Move to folder…")
                                                    onTriggered: folderPickerDialog.openForHost(win.selected.id, win.selected.name, win.selected.group)
                                                    contentItem: RowLayout {
                                                        spacing: 8
                                                        LayoutMirroring.enabled: win.rightToLeft
                                                        LayoutMirroring.childrenInherit: true
                                                        IconGlyph { name: "folder-move"; size: 13; color: theme.foreground }
                                                        Label {
                                                            Layout.fillWidth: true
                                                            text: moveMenuItem.text
                                                            font.pixelSize: theme.fontPx(12)
                                                            color: theme.foreground
                                                        }
                                                    }
                                                }
                                                MenuItem {
                                                    id: dupMenuItem
                                                    implicitHeight: 36
                                                    leftPadding: 10
                                                    rightPadding: 10
                                                    text: qsTr("Duplicate")
                                                    onTriggered: backend.duplicateConnection(win.selected.id)
                                                    contentItem: RowLayout {
                                                        spacing: 8
                                                        LayoutMirroring.enabled: win.rightToLeft
                                                        LayoutMirroring.childrenInherit: true
                                                        IconGlyph { name: "duplicate"; size: 13; color: theme.foreground }
                                                        Label {
                                                            Layout.fillWidth: true
                                                            text: dupMenuItem.text
                                                            font.pixelSize: theme.fontPx(12)
                                                            color: theme.foreground
                                                        }
                                                    }
                                                }
                                                MenuItem {
                                                    id: delMenuItem
                                                    implicitHeight: 36
                                                    leftPadding: 10
                                                    rightPadding: 10
                                                    text: qsTr("Delete")
                                                    onTriggered: deleteDialog.openForHost(win.selected)
                                                    contentItem: RowLayout {
                                                        spacing: 8
                                                        LayoutMirroring.enabled: win.rightToLeft
                                                        LayoutMirroring.childrenInherit: true
                                                        IconGlyph { name: "trash"; size: 13; color: win.dangerColor }
                                                        Label {
                                                            Layout.fillWidth: true
                                                            text: delMenuItem.text
                                                            font.pixelSize: theme.fontPx(12)
                                                            color: win.dangerColor
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    // Security warning card.
                                    Rectangle {
                                        Layout.fillWidth: true
                                        implicitHeight: warnRow.implicitHeight + 16
                                        radius: Math.min(6, theme.radius)
                                        visible: !!win.selected.ignoreCert
                                            || (win.selected.protocol === "web" && (win.selected.displayTarget || "").startsWith("http://"))
                                        color: Qt.rgba(win.warnColor.r, win.warnColor.g, win.warnColor.b, 0.12)
                                        border.width: 1
                                        border.color: Qt.rgba(win.warnColor.r, win.warnColor.g, win.warnColor.b, 0.4)

                                        RowLayout {
                                            id: warnRow
                                            anchors.fill: parent
                                            anchors.margins: 8
                                            spacing: 8
                                            IconGlyph { name: "alert"; size: 14; color: win.warnColor }
                                            Label {
                                                Layout.fillWidth: true
                                                wrapMode: Text.Wrap
                                                font.pixelSize: theme.fontPx(11)
                                                color: win.warnColor
                                                text: win.selected.ignoreCert
                                                    ? qsTr("Certificate verification is disabled.")
                                                    : qsTr("Unencrypted HTTP connection.")
                                            }
                                        }
                                    }

                                    // Credential Resolution card (not applicable to Web browser launches).
                                    Rectangle {
                                        visible: (win.selected.protocol || "ssh") !== "web"
                                        Layout.fillWidth: true
                                        implicitHeight: credCard.implicitHeight + 20
                                        radius: Math.min(6, theme.radius)
                                        color: win.subtleBg
                                        border.width: 1
                                        border.color: win.borderColor

                                        ColumnLayout {
                                            id: credCard
                                            anchors.fill: parent
                                            anchors.margins: 12
                                            spacing: 6

                                            readonly property var res: win.selected.resolvedCredential || {}

                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 6
                                                IconGlyph {
                                                    name: credCard.res.sourceKind === "missing" ? "alert" : (credCard.res.hasKeyringPassword ? "lock" : "key")
                                                    size: 13
                                                    color: credCard.res.sourceKind === "missing" ? win.dangerColor : theme.accent
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("CREDENTIAL")
                                                    font.pixelSize: theme.fontPx(10)
                                                    font.bold: true
                                                    font.letterSpacing: 0.8
                                                    color: win.mutedColor
                                                }
                                                Label {
                                                    visible: !!credCard.res.credentialId && credCard.res.sourceKind !== "missing"
                                                    text: qsTr("Open")
                                                    font.pixelSize: theme.fontPx(11)
                                                    font.bold: true
                                                    font.underline: openCredHover.hovered
                                                    color: theme.accent
                                                    Accessible.role: Accessible.Button
                                                    Accessible.name: qsTr("Open")
                                                    HoverHandler { id: openCredHover }
                                                    MouseArea {
                                                        anchors.fill: parent
                                                        anchors.margins: -6
                                                        cursorShape: Qt.PointingHandCursor
                                                        onClicked: backend.jumpToCredential(credCard.res.credentialId)
                                                    }
                                                }
                                                Label {
                                                    visible: credCard.res.sourceKind === "missing"
                                                    text: qsTr("Fix")
                                                    font.pixelSize: theme.fontPx(11)
                                                    font.bold: true
                                                    font.underline: fixCredHover.hovered
                                                    color: win.dangerColor
                                                    Accessible.role: Accessible.Button
                                                    Accessible.name: qsTr("Fix")
                                                    HoverHandler { id: fixCredHover }
                                                    MouseArea {
                                                        anchors.fill: parent
                                                        anchors.margins: -6
                                                        cursorShape: Qt.PointingHandCursor
                                                        onClicked: connectionDialog.openEdit(win.selected)
                                                    }
                                                }
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                text: win.credSourceLabel(credCard.res)
                                                font.pixelSize: theme.fontPx(12)
                                                font.bold: true
                                                wrapMode: Text.Wrap
                                                color: credCard.res.sourceKind === "missing" ? win.dangerColor : theme.foreground
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                visible: !!(credCard.res.username || credCard.res.keyFile)
                                                font.family: theme.monoFont
                                                font.pixelSize: theme.fontPx(11)
                                                color: win.mutedColor
                                                wrapMode: Text.WrapAnywhere
                                                text: {
                                                    const parts = []
                                                    if (credCard.res.domain && credCard.res.username)
                                                        parts.push(credCard.res.domain + "\\" + credCard.res.username)
                                                    else if (credCard.res.username)
                                                        parts.push(credCard.res.username)
                                                    if (credCard.res.keyFile)
                                                        parts.push(credCard.res.keyFile)
                                                    if (credCard.res.hasKeyringPassword)
                                                        parts.push(qsTr("keyring password"))
                                                    return parts.join(" · ")
                                                }
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                visible: win.selected.protocol === "ssh" && !(credCard.res.username)
                                                font.pixelSize: theme.fontPx(11)
                                                color: win.warnColor
                                                wrapMode: Text.Wrap
                                                text: qsTr("No username configured — SSH will use your local login.")
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                visible: win.selected.protocol === "ssh" && !!credCard.res.hasKeyringPassword && !credCard.res.keyFile
                                                font.pixelSize: theme.fontPx(11)
                                                color: win.warnColor
                                                wrapMode: Text.Wrap
                                                text: qsTr("Saved keyring password is not auto-filled for SSH — SSH will prompt or use your agent.")
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                visible: !!(credCard.res.keyFile) && !!win.selected.keyFileMissing
                                                font.pixelSize: theme.fontPx(11)
                                                color: win.warnColor
                                                wrapMode: Text.Wrap
                                                text: qsTr("SSH key file not found on this machine: %1").arg(credCard.res.keyFile || "")
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                visible: win.selected.protocol === "ssh" && backend.activeWorkspaceLinked && !!(win.selected.extraArgs)
                                                font.pixelSize: theme.fontPx(11)
                                                color: win.warnColor
                                                wrapMode: Text.Wrap
                                                text: qsTr("Shared host uses custom SSH flags: %1").arg(win.selected.extraArgs || "")
                                            }
                                        }
                                    }

                                    // Connection details card.
                                    Rectangle {
                                        Layout.fillWidth: true
                                        implicitHeight: metaGrid.implicitHeight + 22
                                        radius: Math.min(6, theme.radius)
                                        color: win.subtleBg
                                        border.width: 1
                                        border.color: win.borderColor

                                        GridLayout {
                                            id: metaGrid
                                            anchors.fill: parent
                                            anchors.margins: 12
                                            columns: 2
                                            columnSpacing: 12
                                            rowSpacing: 8

                                            Label { text: qsTr("Status"); font.pixelSize: theme.fontPx(11); color: win.mutedColor }
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 6
                                                Rectangle {
                                                    Layout.preferredWidth: 7
                                                    Layout.preferredHeight: 7
                                                    radius: 3.5
                                                    color: win.probeColor(win.selected.probeState || "unknown")
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: win.probeLabel(win.selected)
                                                    font.pixelSize: theme.fontPx(12)
                                                    wrapMode: Text.Wrap
                                                }
                                            }

                                            Label { visible: !!(win.selected.effectiveDeviceType); text: qsTr("Type"); font.pixelSize: theme.fontPx(11); color: win.mutedColor }
                                            RowLayout {
                                                visible: !!(win.selected.effectiveDeviceType)
                                                Layout.fillWidth: true
                                                spacing: 6
                                                IconGlyph {
                                                    name: win.deviceIcon(win.selected.effectiveDeviceType || "")
                                                    size: 12
                                                    color: win.mutedColor
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: win.deviceTypeLabel(win.selected)
                                                    font.pixelSize: theme.fontPx(12)
                                                    wrapMode: Text.Wrap
                                                }
                                            }

                                            Label { text: qsTr("Host"); font.pixelSize: theme.fontPx(11); color: win.mutedColor }
                                            Label { Layout.fillWidth: true; text: win.selected.host || ""; font.family: theme.monoFont; font.pixelSize: theme.fontPx(12); wrapMode: Text.WrapAnywhere }

                                            Label { text: qsTr("Port"); font.pixelSize: theme.fontPx(11); color: win.mutedColor }
                                            Label { text: String(win.selected.port || ""); font.family: theme.monoFont; font.pixelSize: theme.fontPx(12) }

                                            Label { text: qsTr("Last used"); font.pixelSize: theme.fontPx(11); color: win.mutedColor }
                                            Label { Layout.fillWidth: true; font.family: theme.monoFont; font.pixelSize: theme.fontPx(12); text: win.formatLastConnected(win.selected.lastConnected); wrapMode: Text.Wrap }

                                            Label { visible: win.hostOptionsSummary(win.selected) !== ""; text: qsTr("Options"); font.pixelSize: theme.fontPx(11); color: win.mutedColor }
                                            Label { visible: win.hostOptionsSummary(win.selected) !== ""; Layout.fillWidth: true; font.pixelSize: theme.fontPx(12); text: win.hostOptionsSummary(win.selected); wrapMode: Text.Wrap }
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        visible: !!(win.selected.notes)
                                        spacing: 4
                                        Label {
                                            text: qsTr("NOTES")
                                            font.pixelSize: theme.fontPx(10)
                                            font.bold: true
                                            font.letterSpacing: 0.8
                                            color: win.mutedColor
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: win.selected.notes || ""
                                            font.pixelSize: theme.fontPx(12)
                                            wrapMode: Text.Wrap
                                        }
                                    }

                                    Item { Layout.fillHeight: true }
                                }
                            }
                        }

                        // Inspector 1: Credential detail.
                        Item {
                            Label {
                                anchors.centerIn: parent
                                visible: !win.hasCredSelection
                                text: qsTr("Select a credential")
                                color: win.mutedColor
                            }

                            Flickable {
                                anchors.fill: parent
                                visible: win.hasCredSelection
                                contentHeight: credDetailCol.implicitHeight
                                clip: true
                                boundsBehavior: Flickable.StopAtBounds

                                ColumnLayout {
                                    id: credDetailCol
                                    width: parent.width
                                    spacing: 14

                                    readonly property var usage: win.selectedCred.usage || {}

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 8
                                        ProtocolBadge { protocol: win.selectedCred.kind || "password" }
                                        Label {
                                            visible: !!win.selectedCred.isWorkspaceDefault
                                            text: qsTr("Workspace default")
                                            font.pixelSize: theme.fontPx(11)
                                            font.bold: true
                                            color: theme.accent
                                        }
                                        Item { Layout.fillWidth: true }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Label {
                                            Layout.fillWidth: true
                                            text: win.selectedCred.name || ""
                                            font.pixelSize: theme.fontPx(18)
                                            font.bold: true
                                            wrapMode: Text.Wrap
                                        }
                                        TextEdit {
                                            Layout.fillWidth: true
                                            readOnly: true
                                            selectByMouse: true
                                            activeFocusOnTab: false
                                            text: win.selectedCred.summary || ""
                                            font.family: theme.monoFont
                                            font.pixelSize: theme.fontPx(12)
                                            color: win.mutedColor
                                            selectionColor: win.selectionColor
                                            selectedTextColor: theme.foreground
                                            wrapMode: TextEdit.WrapAnywhere
                                        }
                                    }

                                    Button {
                                        id: editCredBtn
                                        Layout.fillWidth: true
                                        implicitHeight: 40
                                        topInset: 0
                                        bottomInset: 0
                                        verticalPadding: 0
                                        Material.roundedScale: theme.radius
                                        focusPolicy: Qt.NoFocus
                                        onClicked: credentialDialog.openEdit(win.selectedCred)
                                        background: Rectangle {
                                            color: theme.accent
                                            radius: Math.min(6, theme.radius)
                                            opacity: !editCredBtn.enabled ? 0.45 : (editCredBtn.down ? 0.84 : (editCredBtn.hovered ? 0.92 : 1.0))
                                        }
                                        contentItem: Label {
                                            text: qsTr("Edit credential")
                                            font.pixelSize: theme.fontPx(12)
                                            font.bold: true
                                            color: theme.accentForeground
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Button {
                                            Layout.fillWidth: true
                                            implicitHeight: 32
                                            topInset: 0
                                            bottomInset: 0
                                            verticalPadding: 0
                                            flat: true
                                            Material.roundedScale: theme.radius
                                            focusPolicy: Qt.NoFocus
                                            onClicked: backend.duplicateCredential(win.selectedCred.id)
                                            contentItem: RowLayout {
                                                spacing: 6
                                                Item { Layout.fillWidth: true }
                                                IconGlyph { name: "duplicate"; size: 13; color: theme.foreground; Layout.alignment: Qt.AlignVCenter }
                                                Label { text: qsTr("Duplicate"); font.pixelSize: theme.fontPx(12); color: theme.foreground; verticalAlignment: Text.AlignVCenter; Layout.alignment: Qt.AlignVCenter }
                                                Item { Layout.fillWidth: true }
                                            }
                                        }
                                        Button {
                                            Layout.fillWidth: true
                                            implicitHeight: 32
                                            topInset: 0
                                            bottomInset: 0
                                            verticalPadding: 0
                                            flat: true
                                            Material.roundedScale: theme.radius
                                            focusPolicy: Qt.NoFocus
                                            onClicked: deleteDialog.openForCredential(win.selectedCred)
                                            contentItem: RowLayout {
                                                spacing: 6
                                                Item { Layout.fillWidth: true }
                                                IconGlyph { name: "trash"; size: 13; color: win.dangerColor; Layout.alignment: Qt.AlignVCenter }
                                                Label { text: qsTr("Delete"); font.pixelSize: theme.fontPx(12); color: win.dangerColor; verticalAlignment: Text.AlignVCenter; Layout.alignment: Qt.AlignVCenter }
                                                Item { Layout.fillWidth: true }
                                            }
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        implicitHeight: credMeta.implicitHeight + 22
                                        radius: Math.min(6, theme.radius)
                                        color: win.subtleBg
                                        border.width: 1
                                        border.color: win.borderColor

                                        GridLayout {
                                            id: credMeta
                                            anchors.fill: parent
                                            anchors.margins: 12
                                            columns: 2
                                            columnSpacing: 12
                                            rowSpacing: 8

                                            Label { visible: !!(win.selectedCred.username); text: qsTr("Username"); font.pixelSize: theme.fontPx(11); color: win.mutedColor }
                                            Label { visible: !!(win.selectedCred.username); Layout.fillWidth: true; text: win.selectedCred.username || ""; font.family: theme.monoFont; font.pixelSize: theme.fontPx(12) }

                                            Label { visible: !!(win.selectedCred.domain); text: qsTr("Domain"); font.pixelSize: theme.fontPx(11); color: win.mutedColor }
                                            Label { visible: !!(win.selectedCred.domain); Layout.fillWidth: true; text: win.selectedCred.domain || ""; font.family: theme.monoFont; font.pixelSize: theme.fontPx(12) }

                                            Label { visible: !!(win.selectedCred.keyFile); text: qsTr("SSH key"); font.pixelSize: theme.fontPx(11); color: win.mutedColor }
                                            Label { visible: !!(win.selectedCred.keyFile); Layout.fillWidth: true; text: win.selectedCred.keyFile || ""; font.family: theme.monoFont; font.pixelSize: theme.fontPx(12); wrapMode: Text.WrapAnywhere }

                                            Label { text: qsTr("Secret"); font.pixelSize: theme.fontPx(11); color: win.mutedColor }
                                            Label {
                                                Layout.fillWidth: true
                                                font.pixelSize: theme.fontPx(12)
                                                text: win.selectedCred.hasKeyringPassword
                                                    ? qsTr("Stored in OS keyring")
                                                    : qsTr("Not stored")
                                            }
                                        }
                                    }

                                    // Used by section.
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 6

                                        Label {
                                            text: qsTr("USED BY")
                                            font.pixelSize: theme.fontPx(10)
                                            font.bold: true
                                            font.letterSpacing: 0.8
                                            color: win.mutedColor
                                        }

                                        Label {
                                            visible: (!credDetailCol.usage.hosts || credDetailCol.usage.hosts.length === 0)
                                                && (!credDetailCol.usage.groups || credDetailCol.usage.groups.length === 0)
                                                && !credDetailCol.usage.isWorkspaceDefault
                                            text: qsTr("Not assigned to any host or group yet.")
                                            font.pixelSize: theme.fontPx(12)
                                            color: win.mutedColor
                                            wrapMode: Text.Wrap
                                        }

                                        Repeater {
                                            model: credDetailCol.usage.groups || []
                                            delegate: Rectangle {
                                                required property string modelData
                                                Layout.fillWidth: true
                                                implicitHeight: theme.spacePx(30)
                                                radius: Math.min(4, theme.radius)
                                                color: usedGrpHover.hovered ? win.hoverBg : win.subtleBg
                                                border.width: 1
                                                border.color: usedGrpHover.hovered ? win.borderColor : "transparent"
                                                HoverHandler { id: usedGrpHover }
                                                RowLayout {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 10
                                                    anchors.rightMargin: 10
                                                    spacing: 6
                                                    IconGlyph { name: "folder"; size: 12; color: theme.accent }
                                                    Label { Layout.fillWidth: true; text: modelData; font.pixelSize: theme.fontPx(12); elide: Text.ElideRight }
                                                }
                                                MouseArea {
                                                    cursorShape: Qt.PointingHandCursor
                                                    anchors.fill: parent
                                                    onClicked: backend.setGroupFilter(modelData)
                                                }
                                            }
                                        }

                                        Repeater {
                                            model: credDetailCol.usage.hosts || []
                                            delegate: Rectangle {
                                                required property var modelData
                                                Layout.fillWidth: true
                                                implicitHeight: theme.spacePx(32)
                                                radius: Math.min(4, theme.radius)
                                                color: usedHostHover.hovered ? win.hoverBg : win.subtleBg
                                                border.width: 1
                                                border.color: usedHostHover.hovered ? win.borderColor : "transparent"
                                                HoverHandler { id: usedHostHover }
                                                RowLayout {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 10
                                                    anchors.rightMargin: 10
                                                    spacing: 8
                                                    ProtocolBadge { protocol: modelData.protocol; compact: true }
                                                    Label { Layout.fillWidth: true; text: modelData.name; font.pixelSize: theme.fontPx(12); elide: Text.ElideRight }
                                                }
                                                MouseArea {
                                                    cursorShape: Qt.PointingHandCursor
                                                    anchors.fill: parent
                                                    onClicked: backend.jumpToHost(modelData.id)
                                                }
                                            }
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        visible: !!(win.selectedCred.notes)
                                        spacing: 4
                                        Label {
                                            text: qsTr("NOTES")
                                            font.pixelSize: theme.fontPx(10)
                                            font.bold: true
                                            font.letterSpacing: 0.8
                                            color: win.mutedColor
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: win.selectedCred.notes || ""
                                            font.pixelSize: theme.fontPx(12)
                                            wrapMode: Text.Wrap
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Bottom status bar.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: theme.spacePx(30)
                color: win.sidebarColor

                Rectangle { anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right; height: 1; color: win.dividerColor }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 12

                    Label {
                        objectName: "statusLabel"
                        Layout.fillWidth: true
                        text: backend.statusMessage
                        font.pixelSize: theme.fontPx(11)
                        color: backend.statusIsError ? win.dangerColor : win.mutedColor
                        elide: Text.ElideRight
                    }

                    Label {
                        text: win.compactWidth
                            ? qsTr("? Shortcuts")
                            : qsTr("V Credentials · / Search · N New · ↵ Connect · ? Shortcuts")
                        font.family: theme.monoFont
                        font.pixelSize: theme.fontPx(10)
                        color: win.mutedColor
                    }
                }
            }
        }

        // Floating drag pill when dragging a host onto a sidebar folder.
        Rectangle {
            id: hostDragProxy
            property string hostId: ""
            property string hostName: ""
            z: 999
            visible: Drag.active
            width: dragProxyRow.implicitWidth + 18
            height: 30
            radius: Math.min(6, theme.radius)
            color: theme.accent
            Drag.active: false
            Drag.keys: ["uplink/host"]
            Drag.hotSpot: Qt.point(width / 2, height / 2)

            RowLayout {
                id: dragProxyRow
                anchors.centerIn: parent
                spacing: 6
                IconGlyph { name: "folder-move"; size: 13; color: theme.accentForeground }
                Label {
                    text: hostDragProxy.hostName
                    font.pixelSize: theme.fontPx(12)
                    font.bold: true
                    color: theme.accentForeground
                }
            }
        }
    }

    // Workspace Switcher popup.
    Popup {
        id: workspacePopup
        objectName: "workspacePopup"
        x: win.rightToLeft ? (win.width - width - 12) : 12
        y: 92
        width: Math.min(348, win.width - 24)
        modal: true
        focus: true
        padding: 0
        onAboutToShow: {
            if (wsSwitcher.visible)
                y = wsSwitcher.mapToItem(win.contentItem, 0, wsSwitcher.height).y + 6
        }
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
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
            signal triggered()

            Layout.fillWidth: true
            Layout.leftMargin: 6
            Layout.rightMargin: 6
            implicitHeight: theme.spacePx(34)
            radius: Math.min(5, theme.radius)
            color: actMouse.pressed
                ? win.pressedBg
                : (actMouse.containsMouse ? win.hoverBg : "transparent")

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
            LayoutMirroring.enabled: win.rightToLeft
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
                    color: win.mutedColor
                }

                Label {
                    text: String(backend.workspaces.length)
                    font.family: theme.monoFont
                    font.pixelSize: theme.fontPx(10)
                    color: win.mutedColor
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
                            required property var modelData
                            readonly property bool active: !!modelData.isActive
                            readonly property bool isLinked: !!modelData.linked
                            readonly property bool isMissing: !!modelData.missing
                            readonly property bool isRo: !!modelData.readOnly
                            readonly property color dotColor: win.wsColorHex(modelData.color)

                            Layout.fillWidth: true
                            Layout.leftMargin: 6
                            Layout.rightMargin: 6
                            implicitHeight: theme.spacePx(48)
                            radius: Math.min(6, theme.radius)
                            color: active
                                ? win.selectionColor
                                : (wpMouse.pressed ? win.pressedBg : (wpMouse.containsMouse ? win.hoverBg : "transparent"))
                            border.width: active ? 1 : 0
                            border.color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.30)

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
                                                ? Qt.rgba(win.warnColor.r, win.warnColor.g, win.warnColor.b, 0.16)
                                                : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                                            border.width: 1
                                            border.color: wsRow.isMissing
                                                ? Qt.rgba(win.warnColor.r, win.warnColor.g, win.warnColor.b, 0.40)
                                                : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.14)

                                            Label {
                                                id: wsBadgeLabel
                                                anchors.centerIn: parent
                                                text: wsRow.isMissing ? qsTr("Missing") : qsTr("RO")
                                                font.pixelSize: theme.fontPx(9)
                                                font.bold: true
                                                color: wsRow.isMissing ? win.warnColor : win.mutedColor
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
                                            color: wsRow.isMissing ? win.warnColor : win.mutedColor
                                        }

                                        Label {
                                            visible: !wsRow.isMissing
                                            Layout.alignment: Qt.AlignVCenter
                                            text: "·"
                                            font.pixelSize: theme.fontPx(10)
                                            color: win.mutedColor
                                            opacity: 0.7
                                        }

                                        IconGlyph {
                                            visible: wsRow.isLinked && !wsRow.isMissing
                                            Layout.alignment: Qt.AlignVCenter
                                            name: "link"
                                            size: 10
                                            color: win.mutedColor
                                        }

                                        Label {
                                            visible: !wsRow.isMissing
                                            Layout.fillWidth: true
                                            Layout.alignment: Qt.AlignVCenter
                                            text: wsRow.isLinked
                                                ? (wsRow.modelData.parentFolder || qsTr("External file"))
                                                : qsTr("Local")
                                            font.pixelSize: theme.fontPx(10)
                                            color: win.mutedColor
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
                                    backend.switchWorkspace(wsRow.modelData.id)
                                    workspacePopup.close()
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
                color: win.dividerColor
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
                    color: win.wsColorHex(backend.activeWorkspace.color || "blue")
                }

                Label {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    text: qsTr("ACTIVE · %1").arg(backend.activeWorkspace.name || "")
                    font.pixelSize: theme.fontPx(10)
                    font.bold: true
                    font.letterSpacing: 0.7
                    color: win.mutedColor
                    elide: Text.ElideRight
                }
            }

            PopupActionRow {
                iconName: "settings"
                labelText: qsTr("Properties…")
                onTriggered: {
                    workspacePopup.close()
                    workspaceDialog.openEdit(backend.activeWorkspace)
                }
            }

            PopupActionRow {
                visible: backend.workspaces.length > 1
                iconName: backend.activeWorkspaceLinked ? "x" : "trash"
                iconColor: backend.activeWorkspaceLinked ? win.mutedColor : win.dangerColor
                labelText: backend.activeWorkspaceLinked ? qsTr("Remove from list") : qsTr("Delete…")
                labelColor: backend.activeWorkspaceLinked ? theme.foreground : win.dangerColor
                onTriggered: {
                    workspacePopup.close()
                    if (backend.activeWorkspaceLinked)
                        deleteDialog.openForUnlinkWorkspace(backend.activeWorkspace)
                    else
                        deleteDialog.openForWorkspace(backend.activeWorkspace)
                }
            }

            // Zone 3: global workspace actions.
            Rectangle {
                Layout.fillWidth: true
                Layout.topMargin: 6
                Layout.bottomMargin: 4
                Layout.preferredHeight: 1
                color: win.dividerColor
            }

            PopupActionRow {
                iconName: "plus"
                iconColor: theme.accent
                labelText: qsTr("New workspace…")
                onTriggered: {
                    workspacePopup.close()
                    workspaceDialog.openNew()
                }
            }

            PopupActionRow {
                Layout.bottomMargin: 6
                iconName: "folder"
                iconColor: win.mutedColor
                labelText: qsTr("Open workspace…")
                onTriggered: {
                    workspacePopup.close()
                    backend.openLinkWorkspacePicker()
                }
            }
        }
    }

    // Group default credential dialog.
    Dialog {
        id: groupCredDialog
        objectName: "groupCredDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        padding: 20
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
            border.width: 1
            radius: theme.radius
        }
        title: qsTr("Group default credential")

        property string groupPath: ""
        property string chosenCredId: ""

        function openFor(path, currentCredId) {
            groupPath = path
            chosenCredId = currentCredId || ""
            let idx = 0
            for (let i = 0; i < backend.allCredentials.length; ++i) {
                if (backend.allCredentials[i].id === chosenCredId) {
                    idx = i + 1
                    break
                }
            }
            gcBox.currentIndex = idx
            open()
        }

        contentItem: ColumnLayout {
            implicitWidth: 380
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: theme.fontPx(12)
                color: win.mutedColor
                text: qsTr("Hosts in \"%1\" using Inherit mode will resolve this credential automatically.").arg(groupCredDialog.groupPath)
            }

            ComboBox {
                id: gcBox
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
                onActivated: groupCredDialog.chosenCredId = currentValue
            }
        }

        footer: Control {
            leftPadding: 20
            rightPadding: 20
            topPadding: 10
            bottomPadding: 18
            contentItem: RowLayout {
                spacing: 8
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true
                Item { Layout.fillWidth: true }
                Button {
                    id: gcCancelBtn
                    text: qsTr("Cancel")
                    flat: true
                    implicitHeight: 36
                    topInset: 0
                    bottomInset: 0
                    verticalPadding: 0
                    leftPadding: 16
                    rightPadding: 16
                    Material.roundedScale: theme.radius
                    onClicked: groupCredDialog.close()
                    contentItem: Label {
                        text: gcCancelBtn.text
                        font.pixelSize: theme.fontPx(12)
                        color: theme.foreground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
                Button {
                    id: gcSaveBtn
                    text: qsTr("Save")
                    implicitHeight: 36
                    topInset: 0
                    bottomInset: 0
                    verticalPadding: 0
                    leftPadding: 18
                    rightPadding: 18
                    Material.roundedScale: theme.radius
                    onClicked: {
                        backend.setGroupDefaultCredential(groupCredDialog.groupPath, groupCredDialog.chosenCredId)
                        groupCredDialog.close()
                    }
                    background: Rectangle {
                        color: theme.accent
                        radius: Math.min(6, theme.radius)
                        opacity: !gcSaveBtn.enabled ? 0.45 : (gcSaveBtn.down ? 0.84 : (gcSaveBtn.hovered ? 0.92 : 1.0))
                    }
                    contentItem: Label {
                        text: gcSaveBtn.text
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

    Dialog {
        id: groupIconDialog
        objectName: "groupIconDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        padding: 20
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
            border.width: 1
            radius: theme.radius
        }
        title: qsTr("Group default icon")

        property string groupPath: ""
        property string chosenType: ""

        function openFor(path, currentType) {
            groupPath = path
            chosenType = currentType || ""
            open()
        }

        contentItem: ColumnLayout {
            implicitWidth: 460
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: theme.fontPx(12)
                color: win.mutedColor
                text: qsTr("Hosts in \"%1\" using Auto will inherit this icon.").arg(groupIconDialog.groupPath)
            }

            GridLayout {
                Layout.fillWidth: true
                columns: 3
                rowSpacing: 6
                columnSpacing: 6

                Repeater {
                    model: [
                        { value: "", label: qsTr("Default"), icon: "folder" },
                        { value: "server", label: qsTr("Server"), icon: "server" },
                        { value: "pc", label: qsTr("PC / Workstation"), icon: "monitor" },
                        { value: "laptop", label: qsTr("Laptop"), icon: "laptop" },
                        { value: "network", label: qsTr("Network"), icon: "network" },
                        { value: "router", label: qsTr("Router"), icon: "router" },
                        { value: "switch", label: qsTr("Switch"), icon: "switch" },
                        { value: "firewall", label: qsTr("Firewall"), icon: "shield" },
                        { value: "ap", label: qsTr("Access Point"), icon: "wifi" },
                        { value: "hypervisor", label: qsTr("Hypervisor"), icon: "cpu" },
                        { value: "container", label: qsTr("Container"), icon: "box" },
                        { value: "database", label: qsTr("Database"), icon: "database" },
                        { value: "storage", label: qsTr("Storage / NAS"), icon: "hard-drive" },
                        { value: "printer", label: qsTr("Printer"), icon: "printer" },
                        { value: "camera", label: qsTr("Camera / NVR"), icon: "video" },
                        { value: "ups", label: qsTr("UPS / Power"), icon: "zap" },
                        { value: "industrial", label: qsTr("Industrial / PLC"), icon: "factory" },
                        { value: "cloud", label: qsTr("Cloud"), icon: "cloud" }
                    ]
                    delegate: Rectangle {
                        id: iconTile
                        required property var modelData
                        readonly property bool selectedTile: groupIconDialog.chosenType === modelData.value
                        Layout.fillWidth: true
                        Layout.preferredHeight: 36
                        radius: Math.min(6, theme.radius)
                        color: selectedTile
                            ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                            : (tileMouse.containsMouse ? win.hoverBg : win.subtleBg)
                        border.width: 1
                        border.color: selectedTile ? theme.accent : win.borderColor

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 9
                            anchors.rightMargin: 8
                            spacing: 7

                            IconGlyph {
                                name: iconTile.modelData.icon
                                size: 14
                                color: iconTile.selectedTile ? theme.accent : theme.foreground
                                opacity: iconTile.modelData.value === "" ? 0.72 : 0.92
                            }
                            Label {
                                Layout.fillWidth: true
                                text: iconTile.modelData.label
                                font.pixelSize: theme.fontPx(11)
                                font.bold: iconTile.selectedTile
                                color: iconTile.selectedTile ? theme.accent : theme.foreground
                                elide: Text.ElideRight
                            }
                        }

                        MouseArea {
                            id: tileMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: groupIconDialog.chosenType = iconTile.modelData.value
                        }
                    }
                }
            }
        }

        footer: Control {
            leftPadding: 20
            rightPadding: 20
            topPadding: 10
            bottomPadding: 18
            contentItem: RowLayout {
                spacing: 8
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true
                Item { Layout.fillWidth: true }
                Button {
                    id: giCancelBtn
                    text: qsTr("Cancel")
                    flat: true
                    implicitHeight: 36
                    topInset: 0
                    bottomInset: 0
                    verticalPadding: 0
                    leftPadding: 16
                    rightPadding: 16
                    Material.roundedScale: theme.radius
                    onClicked: groupIconDialog.close()
                    contentItem: Label {
                        text: giCancelBtn.text
                        font.pixelSize: theme.fontPx(12)
                        color: theme.foreground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
                Button {
                    id: giSaveBtn
                    objectName: "groupIconSaveButton"
                    text: qsTr("Save")
                    implicitHeight: 36
                    topInset: 0
                    bottomInset: 0
                    verticalPadding: 0
                    leftPadding: 18
                    rightPadding: 18
                    Material.roundedScale: theme.radius
                    onClicked: {
                        backend.setGroupDefaultDeviceType(groupIconDialog.groupPath, groupIconDialog.chosenType)
                        groupIconDialog.close()
                    }
                    background: Rectangle {
                        color: theme.accent
                        radius: Math.min(6, theme.radius)
                        opacity: !giSaveBtn.enabled ? 0.45 : (giSaveBtn.down ? 0.84 : (giSaveBtn.hovered ? 0.92 : 1.0))
                    }
                    contentItem: Label {
                        text: giSaveBtn.text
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

    ConnectionDialog { id: connectionDialog }
    CredentialDialog { id: credentialDialog }
    SettingsDialog { id: settingsDialog }
    WorkspaceDialog { id: workspaceDialog }
    ImportExportDialog { id: importExportPopup }
    RdpLoginDialog { id: rdpLoginDialog }
    GroupDialog { id: groupDialog }
    FolderPickerDialog { id: folderPickerDialog }

    Menu {
        id: sidebarTransferMenu
        objectName: "transferMenu"
        parent: Overlay.overlay
        width: 220
        padding: 4
        modal: true
        focus: true
        background: Rectangle {
            implicitWidth: 220
            color: theme.background
            border.color: win.borderColor
            border.width: 1
            radius: Math.min(6, theme.radius)
        }

        function openFor(anchorItem) {
            const targetRoot = Overlay.overlay || win.contentItem
            const pos = anchorItem.mapToItem(targetRoot, win.rightToLeft ? anchorItem.width - width : 0, 0)
            const menuH = contentItem ? (contentItem.implicitHeight + topPadding + bottomPadding) : 80
            x = Math.max(8, Math.min(pos.x, targetRoot.width - width - 8))
            y = Math.max(8, pos.y - menuH - 6)
            open()
        }

        MenuItem {
            id: transferImportItem
            implicitHeight: 36
            leftPadding: 10
            rightPadding: 10
            text: qsTr("Import…")
            onTriggered: importExportPopup.openImport()
            contentItem: RowLayout {
                spacing: 8
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true
                IconGlyph { name: "download"; size: 13; color: theme.foreground }
                Label {
                    Layout.fillWidth: true
                    text: transferImportItem.text
                    font.pixelSize: theme.fontPx(12)
                    color: theme.foreground
                }
                Label {
                    text: "I"
                    font.family: theme.monoFont
                    font.pixelSize: theme.fontPx(10)
                    color: win.mutedColor
                }
            }
        }

        MenuItem {
            id: transferExportItem
            implicitHeight: 36
            leftPadding: 10
            rightPadding: 10
            text: qsTr("Export…")
            onTriggered: importExportPopup.openExport()
            contentItem: RowLayout {
                spacing: 8
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true
                IconGlyph { name: "upload"; size: 13; color: theme.foreground }
                Label {
                    Layout.fillWidth: true
                    text: transferExportItem.text
                    font.pixelSize: theme.fontPx(12)
                    color: theme.foreground
                }
                Label {
                    text: "Ctrl+Shift+E"
                    font.family: theme.monoFont
                    font.pixelSize: theme.fontPx(10)
                    color: win.mutedColor
                }
            }
        }
    }

    Menu {
        id: groupContextMenu
        objectName: "groupContextMenu"
        parent: Overlay.overlay
        property string groupPath: ""
        property int hostCount: 0
        width: 210
        padding: 4
        modal: true
        focus: true
        background: Rectangle {
            implicitWidth: 210
            color: theme.background
            border.color: win.borderColor
            border.width: 1
            radius: Math.min(6, theme.radius)
        }

        function openFor(path, count, anchorItem, px, py) {
            groupPath = path
            hostCount = count
            const targetRoot = Overlay.overlay || win.contentItem
            const pos = anchorItem.mapToItem(targetRoot, px, py)
            x = Math.max(8, Math.min(pos.x, targetRoot.width - width - 8))
            y = Math.max(8, Math.min(pos.y, targetRoot.height - 200))
            open()
        }

        MenuItem {
            id: grpNewSubItem
            implicitHeight: 36
            leftPadding: 10
            rightPadding: 10
            text: qsTr("New subfolder…")
            onTriggered: groupDialog.openCreate(groupContextMenu.groupPath, true)
            contentItem: RowLayout {
                spacing: 8
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true
                IconGlyph { name: "folder-plus"; size: 13; color: theme.accent }
                Label { Layout.fillWidth: true; text: grpNewSubItem.text; font.pixelSize: theme.fontPx(12); color: theme.foreground }
            }
        }
        MenuItem {
            id: grpRenameItem
            implicitHeight: 36
            leftPadding: 10
            rightPadding: 10
            text: qsTr("Rename…")
            onTriggered: groupDialog.openRename(groupContextMenu.groupPath)
            contentItem: RowLayout {
                spacing: 8
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true
                IconGlyph { name: "edit"; size: 13; color: theme.foreground }
                Label { Layout.fillWidth: true; text: grpRenameItem.text; font.pixelSize: theme.fontPx(12); color: theme.foreground }
            }
        }
        MenuItem {
            id: grpMoveItem
            implicitHeight: 36
            leftPadding: 10
            rightPadding: 10
            text: qsTr("Move to…")
            onTriggered: folderPickerDialog.openForGroup(groupContextMenu.groupPath)
            contentItem: RowLayout {
                spacing: 8
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true
                IconGlyph { name: "folder-move"; size: 13; color: theme.foreground }
                Label { Layout.fillWidth: true; text: grpMoveItem.text; font.pixelSize: theme.fontPx(12); color: theme.foreground }
            }
        }
        MenuItem {
            id: grpIconMenuItem
            implicitHeight: 36
            leftPadding: 10
            rightPadding: 10
            text: qsTr("Default icon…")
            onTriggered: {
                let defType = ""
                for (let i = 0; i < backend.groups.length; ++i) {
                    if (backend.groups[i].path === groupContextMenu.groupPath) {
                        defType = backend.groups[i].defaultDeviceType || ""
                        break
                    }
                }
                groupIconDialog.openFor(groupContextMenu.groupPath, defType)
            }
            contentItem: RowLayout {
                spacing: 8
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true
                IconGlyph { name: "grid"; size: 13; color: theme.foreground }
                Label { Layout.fillWidth: true; text: grpIconMenuItem.text; font.pixelSize: theme.fontPx(12); color: theme.foreground }
            }
        }
        MenuItem {
            id: grpCredMenuItem
            implicitHeight: 36
            leftPadding: 10
            rightPadding: 10
            text: qsTr("Default credential…")
            onTriggered: {
                let credId = ""
                for (let i = 0; i < backend.groups.length; ++i) {
                    if (backend.groups[i].path === groupContextMenu.groupPath) {
                        credId = backend.groups[i].defaultCredentialId || ""
                        break
                    }
                }
                groupCredDialog.openFor(groupContextMenu.groupPath, credId)
            }
            contentItem: RowLayout {
                spacing: 8
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true
                IconGlyph { name: "key"; size: 13; color: theme.foreground }
                Label { Layout.fillWidth: true; text: grpCredMenuItem.text; font.pixelSize: theme.fontPx(12); color: theme.foreground }
            }
        }
        MenuItem {
            id: grpDeleteItem
            implicitHeight: 36
            leftPadding: 10
            rightPadding: 10
            text: qsTr("Delete folder")
            onTriggered: deleteDialog.openForGroup(groupContextMenu.groupPath, groupContextMenu.hostCount)
            contentItem: RowLayout {
                spacing: 8
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true
                IconGlyph { name: "trash"; size: 13; color: win.dangerColor }
                Label { Layout.fillWidth: true; text: grpDeleteItem.text; font.pixelSize: theme.fontPx(12); color: win.dangerColor }
            }
        }
    }
    UnreachableDialog {
        id: unreachableDialog
        onEditHostRequested: function(id) {
            backend.setSelectedId(id)
            if (backend.selectedConnection && backend.selectedConnection.id === id)
                connectionDialog.openEdit(backend.selectedConnection)
        }
    }

    Dialog {
        id: deleteDialog
        objectName: "deleteDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        padding: 22
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
            border.width: 1
            radius: theme.radius
        }
        title: deleteKind === "workspace"
            ? qsTr("Delete workspace")
            : (deleteKind === "credential"
               ? qsTr("Delete credential")
               : (deleteKind === "group" ? qsTr("Delete folder") : qsTr("Delete host")))

        property string deleteKind: "host"
        property string targetId: ""
        property string targetName: ""
        property int usageCount: 0
        property int resolvedHostCount: 0

        function openForHost(conn) {
            deleteKind = "host"
            targetId = conn.id || ""
            targetName = conn.name || ""
            usageCount = 0
            resolvedHostCount = 0
            open()
        }

        function openForGroup(path, count) {
            deleteKind = "group"
            targetId = path || ""
            targetName = path || ""
            usageCount = count || 0
            resolvedHostCount = count || 0
            open()
        }

        function openForCredential(cred) {
            deleteKind = "credential"
            targetId = cred.id || ""
            targetName = cred.name || ""
            usageCount = cred.usageCount || 0
            resolvedHostCount = cred.resolvedHostCount || 0
            open()
        }

        function openForWorkspace(ws) {
            deleteKind = "workspace"
            targetId = ws.id || ""
            targetName = ws.name || ""
            usageCount = ws.hostCount || 0
            resolvedHostCount = ws.hostCount || 0
            open()
        }

        function openForUnlinkWorkspace(ws) {
            deleteKind = "unlink"
            targetId = ws.id || ""
            targetName = ws.name || ""
            usageCount = ws.hostCount || 0
            resolvedHostCount = 0
            open()
        }

        contentItem: Item {
            implicitWidth: 360
            implicitHeight: deleteMsg.implicitHeight
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                id: deleteMsg
                width: parent.width
                wrapMode: Text.Wrap
                text: deleteDialog.deleteKind === "unlink"
                    ? qsTr("Unlink shared workspace \"%1\"? The file on disk will not be deleted.").arg(deleteDialog.targetName)
                    : (deleteDialog.deleteKind === "workspace"
                    ? qsTr("Permanently delete workspace \"%1\" and its %2 host entries? This cannot be undone.").arg(deleteDialog.targetName).arg(deleteDialog.usageCount)
                    : (deleteDialog.deleteKind === "credential"
                       ? (deleteDialog.resolvedHostCount > 0 || deleteDialog.usageCount > 0
                          ? qsTr("Remove \"%1\"? It is referenced by %2 direct assignment(s) and %3 host(s).").arg(deleteDialog.targetName).arg(deleteDialog.usageCount).arg(deleteDialog.resolvedHostCount)
                          : qsTr("Remove credential \"%1\"? You can undo with Ctrl+Z.").arg(deleteDialog.targetName))
                       : (deleteDialog.deleteKind === "group"
                          ? (deleteDialog.usageCount > 0
                             ? qsTr("Remove folder \"%1\"? %2 host(s) inside will be moved out, not deleted. You can undo with Ctrl+Z.").arg(deleteDialog.targetName).arg(deleteDialog.usageCount)
                             : qsTr("Remove empty folder \"%1\"? You can undo with Ctrl+Z.").arg(deleteDialog.targetName))
                          : qsTr("Remove \"%1\" from this workspace? You can undo with Ctrl+Z.").arg(deleteDialog.targetName))))
            }
        }

        footer: Control {
            leftPadding: 22
            rightPadding: 22
            topPadding: 12
            bottomPadding: 18
            contentItem: RowLayout {
                spacing: 8
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true

                Item { Layout.fillWidth: true }
                Button {
                    id: delCancelBtn
                    text: qsTr("Cancel")
                    flat: true
                    implicitHeight: 36
                    topInset: 0
                    bottomInset: 0
                    verticalPadding: 0
                    leftPadding: 16
                    rightPadding: 16
                    Material.roundedScale: theme.radius
                    onClicked: deleteDialog.close()
                    contentItem: Label {
                        text: delCancelBtn.text
                        font.pixelSize: theme.fontPx(12)
                        color: theme.foreground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
                Button {
                    id: confirmDeleteBtn
                    text: deleteDialog.deleteKind === "unlink" ? qsTr("Unlink") : qsTr("Delete")
                    implicitHeight: 36
                    topInset: 0
                    bottomInset: 0
                    verticalPadding: 0
                    leftPadding: 18
                    rightPadding: 18
                    Material.roundedScale: theme.radius
                    background: Rectangle {
                        color: win.dangerColor
                        radius: Math.min(6, theme.radius)
                        opacity: !confirmDeleteBtn.enabled ? 0.45 : (confirmDeleteBtn.down ? 0.84 : (confirmDeleteBtn.hovered ? 0.92 : 1.0))
                    }
                    onClicked: {
                        if (deleteDialog.deleteKind === "unlink")
                            backend.unlinkWorkspace(deleteDialog.targetId)
                        else if (deleteDialog.deleteKind === "workspace")
                            backend.deleteWorkspace(deleteDialog.targetId)
                        else if (deleteDialog.deleteKind === "credential")
                            backend.deleteCredential(deleteDialog.targetId)
                        else if (deleteDialog.deleteKind === "group")
                            backend.deleteGroup(deleteDialog.targetId)
                        else
                            backend.deleteConnection(deleteDialog.targetId)
                        deleteDialog.close()
                    }
                    contentItem: Label {
                        text: confirmDeleteBtn.text
                        font.pixelSize: theme.fontPx(12)
                        font.bold: true
                        color: win.contrastOn(win.dangerColor)
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }
    }

    ShortcutOverlay { id: help }
}
