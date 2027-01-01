import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "qrc:/TabCycle.js" as TabCycle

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

    ToolTipStyle {}

    readonly property bool isWin: Qt.platform.os === "windows"
    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color panelColor: theme.colors.lighter_background || theme.background
    readonly property color sidebarColor: theme.colors.dark_background || theme.background
    readonly property color dividerColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, win.isWin ? (theme.light ? 0.07 : 0.08) : 0.12)
    readonly property color borderColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, win.isWin ? 0.10 : (theme.light ? 0.22 : 0.26))
    readonly property color selectionColor: theme.colors.selection || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.16)
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.68 : 0.66)
    readonly property color subtleBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, win.isWin ? (theme.light ? 0.03 : 0.04) : (theme.light ? 0.04 : 0.05))
    readonly property color hoverBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, win.isWin ? (theme.light ? 0.04 : 0.06) : 0.08)
    readonly property color pressedBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, win.isWin ? (theme.light ? 0.07 : 0.09) : 0.16)
    readonly property color dangerColor: theme.colors.red || "#e0265c"
    readonly property color okColor: theme.colors.green || "#587539"
    readonly property color warnColor: theme.colors.orange || "#b15c00"

    property string sidebarLens: "groups" // groups | subnets | types

    readonly property bool isCredView: backend.viewMode === "credentials"
    readonly property bool compactWidth: win.width < 1040
    readonly property bool ultraCompact: win.width < 840
    readonly property int minCenterPaneWidth: 220
    readonly property int rawSidebarWidth: sidebarDivider.dragging
        ? sidebarDivider.previewWidth
        : (backend.sidebarWidth > 0 ? backend.sidebarWidth : (win.ultraCompact ? 176 : (win.compactWidth ? 204 : 244)))
    readonly property int effectiveSidebarWidth: Math.max(176, Math.min(rawSidebarWidth, Math.max(176, win.width - minCenterPaneWidth - 1)))
    readonly property bool compactSidebar: sidebarPane.width < 200
    readonly property bool ultraCompactCenter: centerStack.width < 340
    readonly property bool compactCenter: centerStack.width < 520
    readonly property bool dialogOpen: connectionDialog.opened || credentialDialog.opened
        || workspaceDialog.opened || deleteDialog.opened || groupCredDialog.opened
        || groupIconDialog.opened
        || rdpLoginDialog.opened || unreachableDialog.opened
        || groupDialog.opened || folderPickerDialog.opened || settingsDialog.opened
    readonly property bool modalOpen: dialogOpen || importExportPopup.opened
        || workspacePopup.opened || hostsPane.menuOpen || groupContextMenu.opened
        || protoFilterMenu.opened || sortMenu.opened || help.opened
    readonly property bool typing: searchField.activeFocus || credSearchField.activeFocus || winTitlebarSearch.activeFocus || modalOpen
    readonly property bool controlFocused: !!win.activeFocusItem
        && win.activeFocusItem !== rootItem
        && win.activeFocusItem !== searchField
        && win.activeFocusItem !== credSearchField
        && win.activeFocusItem !== winTitlebarSearch
        && win.activeFocusItem.activeFocusOnTab === true

    function isTitlebarDragPoint(x, y) {
        if (!win.isWin || !winTopBar.visible || y < 0 || y >= winTopBar.height)
            return false
        const pt = rootItem.mapFromItem(null, x, y)
        const sPt = winTitlebarSearchContainer.mapFromItem(rootItem, pt.x, pt.y)
        if (sPt.x >= 0 && sPt.x <= winTitlebarSearchContainer.width && sPt.y >= 0 && sPt.y <= winTitlebarSearchContainer.height)
            return false
        const cPt = winCaptionButtons.mapFromItem(rootItem, pt.x, pt.y)
        if (cPt.x >= 0 && cPt.x <= winCaptionButtons.width && cPt.y >= 0 && cPt.y <= winCaptionButtons.height)
            return false
        return true
    }

    function syncTopbarSearch() {
        const target = win.isCredView ? backend.credentialSearchQuery : backend.searchQuery
        if (winTitlebarSearch.text !== target)
            winTitlebarSearch.text = target
    }

    function focusActiveSearch() {
        if (win.isWin)
            winTitlebarSearch.forceActiveFocus()
        else if (win.isCredView)
            credSearchField.forceActiveFocus()
        else
            searchField.forceActiveFocus()
    }

    function topmostModal() {
        if (deleteDialog.opened) return deleteDialog
        if (groupCredDialog.opened) return groupCredDialog
        if (groupIconDialog.opened) return groupIconDialog
        if (folderPickerDialog.opened) return folderPickerDialog
        if (groupDialog.opened) return groupDialog
        if (rdpLoginDialog.opened) return rdpLoginDialog
        if (unreachableDialog.opened) return unreachableDialog
        if (connectionDialog.opened) return connectionDialog
        if (credentialDialog.opened) return credentialDialog
        if (workspaceDialog.opened) return workspaceDialog
        if (settingsDialog.opened) return settingsDialog
        if (importExportPopup.opened) return importExportPopup
        if (workspacePopup.opened) return workspacePopup
        if (help.opened) return help
        return null
    }

    function cycleTab(forward) {
        const modal = win.topmostModal()
        if (modal)
            TabCycle.cycleModal(modal, win.activeFocusItem, forward)
        else
            TabCycle.cycleRoots([rootItem], win.activeFocusItem, forward)
    }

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
        if (backend.subnetFilter === "__hostnames__") return qsTr("Hostnames")
        if (backend.subnetFilter !== "") return backend.subnetFilter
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
            win.syncTopbarSearch()
        }
        function onViewModeChanged() {
            win.syncTopbarSearch()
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
                if (session)
                    session.notifyWindowClosed()
                return
            }
            const viewer = comp.createObject(null, { session: session }) as Window
            if (!viewer) {
                console.warn("RdpViewerWindow createObject returned null")
                if (session)
                    session.notifyWindowClosed()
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
                if (session)
                    session.notifyWindowClosed()
                return
            }
            const viewer = comp.createObject(null, { session: session }) as Window
            if (!viewer) {
                console.warn("VncViewerWindow createObject returned null")
                if (session)
                    session.notifyWindowClosed()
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
    Shortcut { sequence: "?"; enabled: !searchField.activeFocus && !credSearchField.activeFocus && !winTitlebarSearch.activeFocus && (!win.modalOpen || help.opened); onActivated: help.opened ? help.close() : help.open() }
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
        onActivated: win.focusActiveSearch()
    }
    Shortcut {
        sequence: "Ctrl+F"
        enabled: !win.modalOpen
        onActivated: win.focusActiveSearch()
    }
    Shortcut { sequence: "Up"; enabled: !win.typing; onActivated: backend.selectRelative(-1) }
    Shortcut { sequence: "Down"; enabled: !win.typing; onActivated: backend.selectRelative(1) }
    Shortcut { sequence: "K"; enabled: !win.typing; onActivated: backend.selectRelative(-1) }
    Shortcut { sequence: "J"; enabled: !win.typing; onActivated: backend.selectRelative(1) }
    Shortcut { sequence: "Return"; enabled: !win.typing && !win.controlFocused && !win.isCredView && win.hasSelection; onActivated: backend.connectSelected() }
    Shortcut { sequence: "Space"; enabled: !win.typing && !win.controlFocused && !win.isCredView && win.hasSelection; onActivated: backend.connectSelected() }
    Shortcut { sequence: "Tab"; context: Qt.WindowShortcut; enabled: !hostsPane.menuOpen && !groupContextMenu.opened; onActivated: win.cycleTab(true) }
    Shortcut { sequences: ["Shift+Tab", "Backtab"]; context: Qt.WindowShortcut; enabled: !hostsPane.menuOpen && !groupContextMenu.opened; onActivated: win.cycleTab(false) }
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
            } else if (protoFilterMenu.opened) {
                protoFilterMenu.close()
            } else if (sortMenu.opened) {
                sortMenu.close()
            } else if (hostsPane.menuOpen) {
                hostsPane.closeMenu()
            } else if (importExportPopup.opened) {
                importExportPopup.close()
            } else if (workspacePopup.opened) {
                workspacePopup.close()
            } else if (hostsPane.hasMultiSelection) {
                hostsPane.clearMultiSelect()
            } else if (winTitlebarSearch.activeFocus) {
                if (winTitlebarSearch.text !== "") winTitlebarSearch.text = ""
                winTitlebarSearch.focus = false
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

            // === INTEGRATED WINDOWS 11 TITLEBAR ===
            Rectangle {
                id: winTopBar
                objectName: "winTopBar"
                visible: win.isWin
                Layout.fillWidth: true
                Layout.preferredHeight: 46
                color: theme.background

                // Subtle bottom rule separating the unified titlebar from content.
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: win.dividerColor
                }

                RowLayout {
                    anchors.fill: parent
                    spacing: 0

                    // App title aligned over the sidebar column (no redundant icon).
                    Item {
                        Layout.preferredWidth: win.ultraCompact ? 84 : win.effectiveSidebarWidth
                        Layout.fillHeight: true

                        Label {
                            anchors.left: parent.left
                            anchors.leftMargin: 16
                            anchors.verticalCenter: parent.verticalCenter
                            text: "Uplink"
                            font.pixelSize: theme.fontPx(12)
                            font.weight: Font.Medium
                            color: theme.foreground
                            opacity: win.active ? 0.92 : 0.55
                        }
                    }

                    // Centered Fluent 2 search bar inside the titlebar.
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        Rectangle {
                            id: winTitlebarSearchContainer
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.leftMargin: win.ultraCompact ? 8 : 16
                            width: Math.max(120, Math.min(460, parent.width - (win.ultraCompact ? 16 : 32)))
                            height: 32
                            radius: Math.min(6, theme.radius)
                            color: winTitlebarSearch.activeFocus
                                ? win.panelColor
                                : (winTopSearchHover.containsMouse ? win.panelColor : (theme.light ? Qt.rgba(1, 1, 1, 0.78) : Qt.rgba(1, 1, 1, 0.05)))
                            border.width: winTitlebarSearch.activeFocus ? 1.5 : 1
                            border.color: winTitlebarSearch.activeFocus
                                ? theme.accent
                                : (winTopSearchHover.containsMouse
                                    ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.14)
                                    : win.borderColor)

                            MouseArea {
                                id: winTopSearchHover
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.NoButton
                            }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 6
                                spacing: 7

                                IconGlyph {
                                    name: "search"
                                    size: 14
                                    color: winTitlebarSearch.activeFocus ? theme.accent : win.mutedColor
                                }

                                TextInput {
                                    id: winTitlebarSearch
                                    objectName: win.isWin ? "searchField" : ""
                                    Layout.fillWidth: true
                                    color: theme.foreground
                                    selectionColor: win.selectionColor
                                    selectedTextColor: theme.foreground
                                    selectByMouse: true
                                    font.pixelSize: theme.fontPx(12)
                                    verticalAlignment: TextInput.AlignVCenter
                                    clip: true
                                    onTextChanged: {
                                        if (win.isCredView)
                                            backend.setCredentialSearchQuery(text)
                                        else
                                            backend.setSearchQuery(text)
                                    }
                                    onAccepted: {
                                        winTitlebarSearch.focus = false
                                        if (!win.isCredView && win.hasSelection)
                                            backend.connectSelected()
                                    }

                                    Label {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width
                                        elide: Text.ElideRight
                                        visible: winTitlebarSearch.text === ""
                                        text: win.isCredView
                                            ? qsTr("Search credentials…")
                                            : qsTr("Search hosts, users, groups, or credentials…")
                                        font.pixelSize: theme.fontPx(11.5)
                                        color: win.mutedColor
                                    }
                                }

                                Rectangle {
                                    visible: winTitlebarSearch.text === "" && !winTitlebarSearch.activeFocus
                                    implicitWidth: 20
                                    implicitHeight: 18
                                    radius: Math.min(3, theme.radius)
                                    color: win.subtleBg
                                    border.width: 1
                                    border.color: win.borderColor
                                    Label {
                                        anchors.centerIn: parent
                                        text: "/"
                                        font.family: theme.monoFont
                                        font.pixelSize: theme.fontPx(10.5)
                                        font.bold: true
                                        color: win.mutedColor
                                    }
                                }

                                Button {
                                    visible: winTitlebarSearch.text !== ""
                                    flat: true
                                    implicitWidth: 22
                                    implicitHeight: 22
                                    padding: 0
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.NoFocus
                                    Accessible.name: qsTr("Clear search")
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("Clear search")
                                    onClicked: {
                                        if (win.isCredView)
                                            backend.setCredentialSearchQuery("")
                                        else
                                            backend.setSearchQuery("")
                                    }
                                    contentItem: Item {
                                        IconGlyph { anchors.centerIn: parent; name: "x"; size: 12; color: win.mutedColor }
                                    }
                                }
                            }
                        }
                    }

                    // Native-style Windows 11 caption buttons (Minimize / Maximize / Close).
                    Row {
                        id: winCaptionButtons
                        Layout.fillHeight: true
                        Layout.leftMargin: 12
                        spacing: 0

                        // Minimize
                        Rectangle {
                            width: 46
                            height: winTopBar.height
                            color: minMouse.pressed
                                ? (theme.light ? Qt.rgba(0, 0, 0, 0.09) : Qt.rgba(1, 1, 1, 0.10))
                                : (minMouse.containsMouse
                                    ? (theme.light ? Qt.rgba(0, 0, 0, 0.05) : Qt.rgba(1, 1, 1, 0.07))
                                    : "transparent")
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Minimize")

                            Rectangle {
                                anchors.centerIn: parent
                                width: 10
                                height: 1
                                color: theme.foreground
                                opacity: win.active || minMouse.containsMouse ? 0.9 : 0.5
                            }

                            MouseArea {
                                id: minMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: win.showMinimized()
                            }
                        }

                        // Maximize / Restore
                        Rectangle {
                            width: 46
                            height: winTopBar.height
                            color: maxMouse.pressed
                                ? (theme.light ? Qt.rgba(0, 0, 0, 0.09) : Qt.rgba(1, 1, 1, 0.10))
                                : (maxMouse.containsMouse
                                    ? (theme.light ? Qt.rgba(0, 0, 0, 0.05) : Qt.rgba(1, 1, 1, 0.07))
                                    : "transparent")
                            Accessible.role: Accessible.Button
                            Accessible.name: win.visibility === Window.Maximized ? qsTr("Restore") : qsTr("Maximize")

                            Item {
                                anchors.centerIn: parent
                                width: 10
                                height: 10
                                opacity: win.active || maxMouse.containsMouse ? 0.9 : 0.5

                                // Single square when normal.
                                Rectangle {
                                    visible: win.visibility !== Window.Maximized
                                    anchors.fill: parent
                                    color: "transparent"
                                    border.width: 1
                                    border.color: theme.foreground
                                }

                                // Overlapping squares when maximized.
                                Item {
                                    visible: win.visibility === Window.Maximized
                                    anchors.fill: parent

                                    Rectangle {
                                        x: 2
                                        y: 0
                                        width: 8
                                        height: 8
                                        color: "transparent"
                                        border.width: 1
                                        border.color: theme.foreground
                                    }
                                    Rectangle {
                                        x: 0
                                        y: 2
                                        width: 8
                                        height: 8
                                        color: maxMouse.pressed
                                            ? (theme.light ? "#DFDFDF" : "#373737")
                                            : (maxMouse.containsMouse
                                                ? (theme.light ? "#E6E6E6" : "#2F2F2F")
                                                : theme.background)
                                        border.width: 1
                                        border.color: theme.foreground
                                    }
                                }
                            }

                            MouseArea {
                                id: maxMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: {
                                    if (win.visibility === Window.Maximized)
                                        win.showNormal()
                                    else
                                        win.showMaximized()
                                }
                            }
                        }

                        // Close
                        Rectangle {
                            width: 46
                            height: winTopBar.height
                            color: closeMouse.pressed
                                ? "#B2281B"
                                : (closeMouse.containsMouse ? "#C42B1C" : "transparent")
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Close")

                            Item {
                                anchors.centerIn: parent
                                width: 10
                                height: 10
                                opacity: (win.active || closeMouse.containsMouse) ? 0.95 : 0.5

                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 12.5
                                    height: 1
                                    rotation: 45
                                    antialiasing: true
                                    color: (closeMouse.containsMouse || closeMouse.pressed) ? "#FFFFFF" : theme.foreground
                                }
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 12.5
                                    height: 1
                                    rotation: -45
                                    antialiasing: true
                                    color: (closeMouse.containsMouse || closeMouse.pressed) ? "#FFFFFF" : theme.foreground
                                }
                            }

                            MouseArea {
                                id: closeMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: win.close()
                            }
                        }
                    }
                }
            }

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
                        anchors.margins: 12
                        spacing: 10

                        // Minimal typographic brand bar above workspace switcher (hidden on Windows where the native titlebar shows Uplink).
                        RowLayout {
                            visible: Qt.platform.os !== "windows"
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
                        }

                        // Compact release notification card shown when a newer version is available.
                        Rectangle {
                            id: updateBanner
                            objectName: "updateBanner"
                            readonly property bool isDownloading: updateChecker.state === "downloading"
                            readonly property bool isInstalling: updateChecker.state === "installing"
                            readonly property bool hasError: updateChecker.errorMessage !== "" && !isDownloading && !isInstalling
                            readonly property color statusColor: isInstalling
                                ? win.okColor
                                : (hasError ? win.warnColor : theme.accent)
                            readonly property bool canRunPrimary: !isDownloading && !isInstalling

                            visible: updateChecker.updateAvailable && !updateChecker.dismissed
                            Layout.fillWidth: true
                            implicitHeight: updateBannerCol.implicitHeight + 18
                            radius: Math.min(8, Math.max(4, theme.radius))
                            clip: true
                            color: Qt.rgba(statusColor.r, statusColor.g, statusColor.b, theme.light ? 0.08 : 0.11)
                            border.width: 1
                            border.color: Qt.rgba(statusColor.r, statusColor.g, statusColor.b, theme.light ? 0.32 : 0.38)

                            // Left status accent stripe.
                            Rectangle {
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                width: 3
                                color: updateBanner.statusColor
                            }

                            ColumnLayout {
                                id: updateBannerCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.leftMargin: 11
                                anchors.rightMargin: 8
                                anchors.topMargin: 9
                                spacing: 8

                                // Header: icon badge, title, version pill, close button.
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 7

                                    Rectangle {
                                        Layout.preferredWidth: 22
                                        Layout.preferredHeight: 22
                                        radius: Math.min(6, Math.max(3, theme.radius))
                                        color: Qt.rgba(updateBanner.statusColor.r, updateBanner.statusColor.g, updateBanner.statusColor.b, 0.18)
                                        Layout.alignment: Qt.AlignVCenter

                                        IconGlyph {
                                            id: updateBannerIcon
                                            anchors.centerIn: parent
                                            size: 12
                                            strokeWidth: 2.1
                                            color: updateBanner.statusColor
                                            name: {
                                                if (updateBanner.isDownloading) return "refresh"
                                                if (updateBanner.isInstalling) return "check"
                                                if (updateBanner.hasError) return "alert"
                                                return "download"
                                            }

                                            RotationAnimation on rotation {
                                                running: updateBanner.isDownloading
                                                from: 0
                                                to: 360
                                                duration: 900
                                                loops: Animation.Infinite
                                                onRunningChanged: if (!running) updateBannerIcon.rotation = 0
                                            }
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 1

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 5

                                            Label {
                                                Layout.fillWidth: true
                                                text: {
                                                    if (updateBanner.isDownloading)
                                                        return qsTr("Downloading…")
                                                    if (updateBanner.isInstalling)
                                                        return qsTr("Installing update")
                                                    if (updateBanner.hasError)
                                                        return qsTr("Update failed")
                                                    return qsTr("Update available")
                                                }
                                                font.pixelSize: theme.fontPx(11)
                                                font.bold: true
                                                color: theme.foreground
                                                elide: Text.ElideRight
                                            }

                                            Rectangle {
                                                visible: !updateBanner.isDownloading
                                                radius: Math.min(4, Math.max(2, theme.radius))
                                                color: Qt.rgba(updateBanner.statusColor.r, updateBanner.statusColor.g, updateBanner.statusColor.b, 0.16)
                                                implicitWidth: verPillLbl.implicitWidth + 8
                                                implicitHeight: verPillLbl.implicitHeight + 3

                                                Label {
                                                    id: verPillLbl
                                                    anchors.centerIn: parent
                                                    text: "v" + updateChecker.latestVersion
                                                    font.family: theme.monoFont
                                                    font.pixelSize: theme.fontPx(9)
                                                    font.bold: true
                                                    color: updateBanner.statusColor
                                                }
                                            }

                                            Label {
                                                visible: updateBanner.isDownloading && updateChecker.downloadProgress >= 0
                                                text: updateChecker.downloadProgress + "%"
                                                font.family: theme.monoFont
                                                font.pixelSize: theme.fontPx(10)
                                                font.bold: true
                                                color: updateBanner.statusColor
                                            }
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            visible: !updateBanner.hasError && !updateBanner.isDownloading && !updateBanner.isInstalling
                                            text: "v" + updateChecker.currentVersion + " → v" + updateChecker.latestVersion
                                            font.family: theme.monoFont
                                            font.pixelSize: theme.fontPx(9.5)
                                            color: win.mutedColor
                                            elide: Text.ElideRight
                                        }
                                    }

                                    Button {
                                        id: dismissUpdateBtn
                                        objectName: "dismissUpdateButton"
                                        Layout.alignment: Qt.AlignTop
                                        flat: true
                                        implicitWidth: 20
                                        implicitHeight: 20
                                        topInset: 0
                                        bottomInset: 0
                                        padding: 0
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        Accessible.name: qsTr("Dismiss update notice")
                                        ToolTip.visible: hovered
                                        ToolTip.text: qsTr("Dismiss update notice")
                                        onClicked: updateChecker.dismiss()
                                        background: Rectangle {
                                            radius: Math.min(4, theme.radius)
                                            color: dismissUpdateBtn.hovered ? win.hoverBg : "transparent"
                                        }
                                        contentItem: Item {
                                            IconGlyph {
                                                anchors.centerIn: parent
                                                name: "x"
                                                size: 11
                                                color: dismissUpdateBtn.hovered ? theme.foreground : win.mutedColor
                                            }
                                        }
                                    }
                                }

                                // Determinate / indeterminate progress bar while downloading.
                                Rectangle {
                                    id: updateProgressTrack
                                    visible: updateBanner.isDownloading
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 4
                                    radius: 2
                                    clip: true
                                    color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.12 : 0.14)

                                    Rectangle {
                                        id: updateProgressFill
                                        height: parent.height
                                        radius: 2
                                        color: updateBanner.statusColor
                                        property real indeterminatePos: -0.35
                                        width: updateChecker.downloadProgress >= 0
                                            ? parent.width * Math.max(0.03, Math.min(1, updateChecker.downloadProgress / 100.0))
                                            : parent.width * 0.35
                                        x: updateChecker.downloadProgress >= 0
                                            ? 0
                                            : parent.width * indeterminatePos

                                        Behavior on width {
                                            enabled: updateChecker.downloadProgress >= 0
                                            NumberAnimation { duration: 120 }
                                        }
                                        SequentialAnimation on indeterminatePos {
                                            running: updateBanner.isDownloading && updateChecker.downloadProgress < 0
                                            loops: Animation.Infinite
                                            NumberAnimation { from: -0.35; to: 1.0; duration: 1100; easing.type: Easing.InOutQuad }
                                        }
                                    }
                                }

                                // Terminal installation hint.
                                Label {
                                    visible: updateBanner.isInstalling
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    font.pixelSize: theme.fontPx(10)
                                    color: win.mutedColor
                                    text: qsTr("Installing in terminal — restart Uplink when done.")
                                }

                                // Error detail line when download/checksum/launcher failed.
                                Label {
                                    visible: updateBanner.hasError
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 3
                                    elide: Text.ElideRight
                                    font.pixelSize: theme.fontPx(10)
                                    color: win.warnColor
                                    text: updateChecker.errorMessage
                                }

                                // Primary + secondary action row.
                                RowLayout {
                                    visible: updateBanner.canRunPrimary
                                    Layout.fillWidth: true
                                    spacing: 6

                                    Button {
                                        id: updatePrimaryBtn
                                        objectName: "updatePrimaryButton"
                                        Layout.fillWidth: true
                                        implicitHeight: 26
                                        topInset: 0
                                        bottomInset: 0
                                        leftPadding: 10
                                        rightPadding: 10
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        text: updateChecker.canInstallUpdate
                                            ? (updateBanner.hasError ? qsTr("Retry") : qsTr("Install"))
                                            : qsTr("Open release")
                                        ToolTip.visible: hovered
                                        ToolTip.delay: 350
                                        ToolTip.text: updateChecker.canInstallUpdate
                                            ? qsTr("Click to download and install v%1").arg(updateChecker.latestVersion)
                                            : qsTr("Open release")
                                        onClicked: {
                                            if (updateChecker.canInstallUpdate)
                                                updateChecker.installUpdate()
                                            else
                                                updateChecker.openReleasePage()
                                        }
                                        background: Rectangle {
                                            radius: Math.min(5, Math.max(3, theme.radius))
                                            color: updateBanner.hasError ? win.warnColor : theme.accent
                                            opacity: updatePrimaryBtn.down ? 0.82 : (updatePrimaryBtn.hovered ? 0.92 : 1.0)
                                        }
                                        contentItem: RowLayout {
                                            spacing: 5
                                            Item { Layout.fillWidth: true }
                                            IconGlyph {
                                                name: updateChecker.canInstallUpdate ? (updateBanner.hasError ? "refresh" : "download") : "link"
                                                size: 11
                                                strokeWidth: 2.2
                                                color: theme.accentForeground
                                            }
                                            Label {
                                                text: updatePrimaryBtn.text
                                                font.pixelSize: theme.fontPx(10.5)
                                                font.bold: true
                                                color: theme.accentForeground
                                            }
                                            Item { Layout.fillWidth: true }
                                        }
                                    }

                                    Button {
                                        id: openReleaseBtn
                                        objectName: "openReleaseButton"
                                        visible: updateChecker.canInstallUpdate
                                        implicitHeight: 26
                                        implicitWidth: 28
                                        topInset: 0
                                        bottomInset: 0
                                        padding: 0
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        Accessible.name: qsTr("Open release")
                                        ToolTip.visible: hovered
                                        ToolTip.delay: 250
                                        ToolTip.text: qsTr("Release notes")
                                        onClicked: updateChecker.openReleasePage()
                                        background: Rectangle {
                                            radius: Math.min(5, Math.max(3, theme.radius))
                                            color: openReleaseBtn.hovered ? win.hoverBg : "transparent"
                                            border.width: 1
                                            border.color: win.borderColor
                                        }
                                        contentItem: Item {
                                            IconGlyph {
                                                anchors.centerIn: parent
                                                name: "link"
                                                size: 11
                                                color: openReleaseBtn.hovered ? theme.foreground : win.mutedColor
                                            }
                                        }
                                    }
                                }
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
                                    border.color: win.isWin ? win.borderColor : win.dividerColor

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
                                    border.color: win.isWin ? win.borderColor : win.dividerColor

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
                                spacing: 2

                                Label {
                                    Layout.fillWidth: true
                                    text: win.sidebarLens === "subnets"
                                        ? qsTr("SUBNETS")
                                        : (win.sidebarLens === "types" ? qsTr("TYPES") : qsTr("GROUPS"))
                                    font.pixelSize: theme.fontPx(10)
                                    font.bold: true
                                    font.letterSpacing: 0.9
                                    color: win.mutedColor
                                    elide: Text.ElideRight
                                }

                                Repeater {
                                    model: [
                                        { key: "groups", icon: "folder", tip: qsTr("Groups") },
                                        { key: "subnets", icon: "network", tip: qsTr("Subnets") },
                                        { key: "types", icon: "grid", tip: qsTr("Device types") }
                                    ]
                                    delegate: Button {
                                        required property var modelData
                                        readonly property bool active: win.sidebarLens === modelData.key
                                        objectName: "sidebarLens_" + modelData.key
                                        flat: true
                                        implicitWidth: 22
                                        implicitHeight: 22
                                        padding: 0; leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                                        leftInset: 0; rightInset: 0; topInset: 0; bottomInset: 0
                                        focusPolicy: Qt.NoFocus
                                        Accessible.name: modelData.tip
                                        ToolTip.visible: hovered
                                        ToolTip.text: modelData.tip
                                        onClicked: win.sidebarLens = modelData.key
                                        background: Rectangle {
                                            implicitWidth: 22
                                            implicitHeight: 22
                                            radius: Math.min(4, theme.radius)
                                            color: active ? win.selectionColor : (parent.hovered ? win.hoverBg : "transparent")
                                        }
                                        contentItem: Item {
                                            IconGlyph {
                                                anchors.centerIn: parent
                                                name: modelData.icon
                                                size: 12
                                                color: active ? theme.accent : win.mutedColor
                                            }
                                        }
                                    }
                                }

                                Button {
                                    objectName: "newFolderButton"
                                    visible: win.sidebarLens === "groups"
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
                                visible: win.sidebarLens === "groups"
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

                            ListView {
                                id: subnetSidebarList
                                objectName: "subnetSidebarList"
                                visible: win.sidebarLens === "subnets"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                spacing: 1
                                model: backend.subnetTree
                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                                delegate: Rectangle {
                                    required property var modelData
                                    readonly property bool active: backend.subnetFilter === modelData.key
                                    width: ListView.view.width
                                    height: theme.spacePx(30)
                                    radius: Math.min(4, theme.radius)
                                    color: active ? win.selectionColor : (subHover.hovered ? win.hoverBg : "transparent")
                                    HoverHandler { id: subHover }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: backend.setSubnetFilter(active ? "" : modelData.key)
                                    }
                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 10
                                        anchors.rightMargin: 8
                                        spacing: 7
                                        IconGlyph { name: modelData.isHostnames ? "link" : "network"; size: 13; color: active ? theme.accent : win.mutedColor }
                                        Label {
                                            Layout.fillWidth: true
                                            text: modelData.label
                                            font.family: modelData.isHostnames ? Qt.application.font.family : theme.monoFont
                                            font.pixelSize: theme.fontPx(modelData.isHostnames ? 12 : 11.5)
                                            font.bold: active
                                            elide: Text.ElideRight
                                        }
                                        Label { text: String(modelData.count); font.family: theme.monoFont; font.pixelSize: theme.fontPx(10); color: active ? theme.foreground : win.mutedColor }
                                    }
                                }
                                Label {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    anchors.top: parent.top
                                    anchors.topMargin: 16
                                    visible: backend.subnetTree.length === 0
                                    text: qsTr("No subnets yet")
                                    font.pixelSize: theme.fontPx(12)
                                    color: win.mutedColor
                                }
                            }

                            ListView {
                                id: typeSidebarList
                                objectName: "typeSidebarList"
                                visible: win.sidebarLens === "types"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                spacing: 1
                                model: backend.deviceTypeTree
                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                                delegate: Rectangle {
                                    required property var modelData
                                    readonly property bool active: backend.deviceTypeFilter === modelData.key
                                    width: ListView.view.width
                                    height: theme.spacePx(30)
                                    radius: Math.min(4, theme.radius)
                                    color: active ? win.selectionColor : (typHover.hovered ? win.hoverBg : "transparent")
                                    HoverHandler { id: typHover }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            backend.setSubnetFilter("")
                                            backend.setDeviceTypeFilter(active ? "all" : modelData.key)
                                        }
                                    }
                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 10
                                        anchors.rightMargin: 8
                                        spacing: 7
                                        IconGlyph { name: modelData.key === "__untyped__" ? "grid" : win.deviceIcon(modelData.key); size: 13; color: active ? theme.accent : win.mutedColor }
                                        Label {
                                            Layout.fillWidth: true
                                            text: modelData.key === "__untyped__" ? qsTr("Other") : win.deviceTypeName(modelData.key)
                                            font.pixelSize: theme.fontPx(12)
                                            font.bold: active
                                            elide: Text.ElideRight
                                        }
                                        Label { text: String(modelData.count); font.family: theme.monoFont; font.pixelSize: theme.fontPx(10); color: active ? theme.foreground : win.mutedColor }
                                    }
                                }
                                Label {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    anchors.top: parent.top
                                    anchors.topMargin: 16
                                    visible: backend.deviceTypeTree.length === 0
                                    text: qsTr("No hosts yet")
                                    font.pixelSize: theme.fontPx(12)
                                    color: win.mutedColor
                                }
                            }
                        }

                        // Credentials sidebar spacer.
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: win.isCredView
                            spacing: 10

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

                        // Bottom utility actions (Version / update check, Settings, Shortcuts).
                        RowLayout {
                            id: sidebarUtilityRow
                            objectName: "sidebarUtilityRow"
                            Layout.fillWidth: true
                            Layout.preferredHeight: theme.spacePx(30)
                            spacing: 4

                            Rectangle {
                                id: versionBtn
                                objectName: "versionCheckButton"
                                readonly property string updState: updateChecker.state
                                readonly property bool hovered: versionHover.hovered
                                readonly property bool hasUpdate: updateChecker.updateAvailable
                                Layout.alignment: Qt.AlignVCenter
                                implicitWidth: versionBtnRow.implicitWidth + 10
                                implicitHeight: Math.max(theme.spacePx(22), versionBtnRow.implicitHeight + 6)
                                radius: Math.min(4, theme.radius)
                                activeFocusOnTab: true
                                Keys.onReturnPressed: function(ev) {
                                    ev.accepted = true
                                    if (updateChecker.updateAvailable) {
                                        if (updateChecker.dismissed)
                                            updateChecker.resetDismissed()
                                        else if (updateChecker.canInstallUpdate)
                                            updateChecker.installUpdate()
                                        else
                                            updateChecker.openReleasePage()
                                    } else {
                                        updateChecker.checkNow()
                                    }
                                }
                                Keys.onSpacePressed: function(ev) {
                                    ev.accepted = true
                                    if (updateChecker.updateAvailable) {
                                        if (updateChecker.dismissed)
                                            updateChecker.resetDismissed()
                                        else if (updateChecker.canInstallUpdate)
                                            updateChecker.installUpdate()
                                        else
                                            updateChecker.openReleasePage()
                                    } else {
                                        updateChecker.checkNow()
                                    }
                                }
                                color: hasUpdate
                                    ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, hovered ? 0.22 : 0.14)
                                    : (hovered ? win.hoverBg : "transparent")
                                border.width: versionBtn.activeFocus ? 1.5 : (hasUpdate ? 1 : 0)
                                border.color: versionBtn.activeFocus ? theme.accent : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.55)
                                Accessible.role: Accessible.Button
                                Accessible.name: versionBtn.tooltipText

                                readonly property string tooltipText: {
                                    const _lang = translator.language
                                    if (updState === "checking")
                                        return qsTr("Checking for updates…")
                                    if (updState === "downloading") {
                                        return updateChecker.downloadProgress >= 0
                                            ? qsTr("Downloading v%1… (%2%)").arg(updateChecker.latestVersion).arg(updateChecker.downloadProgress)
                                            : qsTr("Downloading v%1…").arg(updateChecker.latestVersion)
                                    }
                                    if (updState === "installing")
                                        return qsTr("Installing v%1 in terminal — restart Uplink when done").arg(updateChecker.latestVersion)
                                    if (updState === "update_available") {
                                        if (updateChecker.errorMessage !== "")
                                            return qsTr("Update failed: %1").arg(updateChecker.errorMessage)
                                        if (updateChecker.dismissed)
                                            return qsTr("Update available: v%1 — click to show").arg(updateChecker.latestVersion)
                                        if (updateChecker.canInstallUpdate)
                                            return qsTr("Update available: v%1 — click to install").arg(updateChecker.latestVersion)
                                        return qsTr("Update available: v%1 — click to open release").arg(updateChecker.latestVersion)
                                    }
                                    if (updState === "up_to_date")
                                        return qsTr("Up to date (v%1) — click to recheck").arg(updateChecker.currentVersion)
                                    if (updState === "error")
                                        return qsTr("Update check failed — click to retry")
                                    return qsTr("Check for updates")
                                }

                                HoverHandler { id: versionHover }

                                ToolTip.visible: versionHover.hovered
                                ToolTip.delay: 350
                                ToolTip.text: versionBtn.tooltipText

                                RowLayout {
                                    id: versionBtnRow
                                    anchors.centerIn: parent
                                    spacing: 4

                                    Label {
                                        objectName: "versionLabel"
                                        text: "v" + Qt.application.version
                                        font.family: theme.monoFont
                                        font.pixelSize: theme.fontPx(10)
                                        color: versionBtn.hasUpdate
                                            ? theme.accent
                                            : (versionBtn.hovered ? theme.foreground : theme.textFaint)
                                        Layout.alignment: Qt.AlignVCenter
                                    }

                                    IconGlyph {
                                        id: versionStatusIcon
                                        visible: versionBtn.updState !== "idle" && versionBtn.updState !== "up_to_date"
                                        size: 10
                                        strokeWidth: 2.2
                                        Layout.alignment: Qt.AlignVCenter
                                        name: {
                                            if (versionBtn.updState === "checking" || versionBtn.updState === "downloading") return "refresh"
                                            if (versionBtn.updState === "installing") return "check"
                                            if (versionBtn.updState === "update_available")
                                                return updateChecker.errorMessage !== "" ? "alert" : "download"
                                            if (versionBtn.updState === "error") return "alert"
                                            return ""
                                        }
                                        color: {
                                            if (versionBtn.updState === "downloading") return theme.accent
                                            if (versionBtn.updState === "installing") return win.okColor
                                            if (versionBtn.updState === "update_available")
                                                return updateChecker.errorMessage !== "" ? win.warnColor : theme.accent
                                            if (versionBtn.updState === "error") return win.warnColor
                                            return win.mutedColor
                                        }

                                        RotationAnimation on rotation {
                                            running: versionBtn.updState === "checking" || versionBtn.updState === "downloading"
                                            from: 0
                                            to: 360
                                            duration: 900
                                            loops: Animation.Infinite
                                            onRunningChanged: if (!running) versionStatusIcon.rotation = 0
                                        }
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (updateChecker.updateAvailable) {
                                            if (updateChecker.dismissed)
                                                updateChecker.resetDismissed()
                                            else if (updateChecker.canInstallUpdate)
                                                updateChecker.installUpdate()
                                            else
                                                updateChecker.openReleasePage()
                                        } else {
                                            updateChecker.checkNow()
                                        }
                                    }
                                }
                            }

                            Item { Layout.fillWidth: true }

                                Button {
                                    id: settingsBtn
                                    objectName: "settingsButton"
                                    Layout.preferredWidth: theme.spacePx(30)
                                    Layout.minimumWidth: theme.spacePx(30)
                                    Layout.preferredHeight: theme.spacePx(30)
                                    Layout.alignment: Qt.AlignVCenter
                                    implicitWidth: theme.spacePx(30)
                                    implicitHeight: theme.spacePx(30)
                                    topInset: 0
                                    bottomInset: 0
                                    leftInset: 0
                                    rightInset: 0
                                    padding: 0
                                    leftPadding: 0
                                    rightPadding: 0
                                    topPadding: 0
                                    bottomPadding: 0
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.TabFocus
                                    Accessible.name: qsTr("Settings")
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("Settings")
                                    onClicked: settingsDialog.opened ? settingsDialog.close() : settingsDialog.openSettings()
                                    background: Rectangle {
                                        implicitWidth: theme.spacePx(30)
                                        implicitHeight: theme.spacePx(30)
                                        radius: Math.min(4, theme.radius)
                                        color: settingsBtn.down ? win.pressedBg : (settingsBtn.hovered ? win.hoverBg : "transparent")
                                        border.width: settingsBtn.activeFocus ? 1.5 : 0
                                        border.color: theme.accent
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
                                    Layout.preferredWidth: theme.spacePx(30)
                                    Layout.minimumWidth: theme.spacePx(30)
                                    Layout.preferredHeight: theme.spacePx(30)
                                    Layout.alignment: Qt.AlignVCenter
                                    implicitWidth: theme.spacePx(30)
                                    implicitHeight: theme.spacePx(30)
                                    topInset: 0
                                    bottomInset: 0
                                    leftInset: 0
                                    rightInset: 0
                                    padding: 0
                                    leftPadding: 0
                                    rightPadding: 0
                                    topPadding: 0
                                    bottomPadding: 0
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.TabFocus
                                    Accessible.name: qsTr("Keyboard shortcuts")
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("Keyboard shortcuts")
                                    onClicked: help.opened ? help.close() : help.open()
                                    background: Rectangle {
                                        implicitWidth: theme.spacePx(30)
                                        implicitHeight: theme.spacePx(30)
                                        radius: Math.min(4, theme.radius)
                                        color: shortcutsBtn.down ? win.pressedBg : (shortcutsBtn.hovered ? win.hoverBg : "transparent")
                                        border.width: shortcutsBtn.activeFocus ? 1.5 : 0
                                        border.color: theme.accent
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
                            const maxW = Math.min(380, Math.max(176, win.width - win.minCenterPaneWidth - 1))
                            sidebarDivider.previewWidth = Math.max(176, Math.min(maxW, Math.round(sidebarDivider.dragStartWidth + sign * dx)))
                        }
                        onReleased: {
                            if (!sidebarDivider.dragging)
                                return
                            const finalW = sidebarDivider.previewWidth
                            sidebarDivider.dragging = false
                            backend.setColumnWidths(finalW, 0)
                        }
                        onCanceled: sidebarDivider.dragging = false
                        onDoubleClicked: {
                            sidebarDivider.dragging = false
                            backend.setColumnWidths(0, 0)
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

                            // Search bar + primary New host CTA (moved into unified titlebar on Windows).
                            RowLayout {
                                visible: !win.isWin
                                Layout.fillWidth: true
                                spacing: 8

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
                                            objectName: win.isWin ? "" : "searchField"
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

                                Button {
                                    id: newBtn
                                    objectName: "newButton"
                                    Layout.preferredHeight: theme.spacePx(40)
                                    implicitWidth: win.ultraCompactCenter ? theme.spacePx(40) : (newBtnRow.implicitWidth + 24)
                                    topInset: 0
                                    bottomInset: 0
                                    verticalPadding: 0
                                    leftPadding: win.ultraCompactCenter ? 0 : 12
                                    rightPadding: win.ultraCompactCenter ? 0 : 12
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.NoFocus
                                    Accessible.name: qsTr("New host")
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("New host")
                                    onClicked: connectionDialog.openNew(backend.groupFilter)
                                    background: Rectangle {
                                        color: newBtn.down
                                            ? (theme.light ? Qt.darker(theme.accent, 1.16) : Qt.darker(theme.accent, 1.12))
                                            : (newBtn.hovered
                                                ? (theme.light ? Qt.darker(theme.accent, 1.08) : Qt.lighter(theme.accent, 1.08))
                                                : theme.accent)
                                        radius: Math.min(win.isWin ? 4 : 6, theme.radius)
                                        border.width: win.isWin ? 1 : 0
                                        border.color: theme.light ? Qt.rgba(0, 0, 0, 0.08) : Qt.rgba(255, 255, 255, 0.10)
                                    }
                                    contentItem: RowLayout {
                                        id: newBtnRow
                                        spacing: 6
                                        Item { Layout.fillWidth: true }
                                        IconGlyph {
                                            name: "plus"
                                            size: 14
                                            color: theme.accentForeground
                                            Layout.alignment: Qt.AlignVCenter
                                        }
                                        Label {
                                            visible: !win.ultraCompactCenter
                                            text: qsTr("New host")
                                            font.pixelSize: theme.fontPx(12)
                                            font.bold: true
                                            color: theme.accentForeground
                                            Layout.alignment: Qt.AlignVCenter
                                        }
                                        Item { Layout.fillWidth: true }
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
                                        padding: 4
                                        Material.roundedScale: theme.radius
                                        background: Rectangle {
                                            color: win.panelColor
                                            border.color: win.borderColor
                                            border.width: 1
                                            radius: Math.min(8, theme.radius)
                                        }

                                        MenuItem {
                                            visible: protoFilterBtn.filtered
                                            width: parent.width
                                            height: protoFilterBtn.filtered ? 34 : 0
                                            onTriggered: {
                                                backend.setProtocolFilter("all")
                                                backend.setDeviceTypeFilter("all")
                                            }
                                            contentItem: RowLayout {
                                                spacing: 8
                                                IconGlyph { name: "x"; size: 12; color: theme.accent }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Clear filters")
                                                    font.pixelSize: theme.fontPx(12)
                                                    font.weight: Font.Medium
                                                    color: theme.accent
                                                }
                                            }
                                        }

                                        MenuSeparator { visible: protoFilterBtn.filtered; height: protoFilterBtn.filtered ? implicitHeight : 0 }

                                        MenuItem {
                                            enabled: false
                                            height: 24
                                            contentItem: Label {
                                                text: qsTr("PROTOCOL")
                                                font.pixelSize: theme.fontPx(10)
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
                                                font.pixelSize: theme.fontPx(10)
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
                                    }
                                }

                                Button {
                                    id: checkVisibleBtn
                                    flat: true
                                    Layout.alignment: Qt.AlignVCenter
                                    implicitWidth: theme.spacePx(32)
                                    implicitHeight: theme.spacePx(32)
                                    topInset: 0
                                    bottomInset: 0
                                    padding: 0
                                    enabled: backend.filteredCount > 0 && !backend.probing
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.NoFocus
                                    Accessible.name: backend.probing ? qsTr("Checking…") : qsTr("Check")
                                    ToolTip.visible: hovered
                                    ToolTip.text: backend.probing ? qsTr("Checking…") : qsTr("Check")
                                    onClicked: backend.probeVisible()
                                    background: Rectangle {
                                        radius: Math.min(4, theme.radius)
                                        color: checkVisibleBtn.down ? win.pressedBg : (checkVisibleBtn.hovered ? win.hoverBg : "transparent")
                                    }
                                    contentItem: Item {
                                        IconGlyph {
                                            anchors.centerIn: parent
                                            name: "activity"
                                            size: 13
                                            color: backend.probing ? theme.accent : theme.foreground
                                        }
                                    }
                                }

                                Button {
                                    id: sortBtn
                                    objectName: "sortCombo"
                                    flat: true
                                    readonly property string currentSortIcon: {
                                        switch (backend.sortMode) {
                                        case "recent": return "clock"
                                        case "protocol": return "layers"
                                        case "group": return "folder"
                                        default: return "arrow-up-down"
                                        }
                                    }
                                    readonly property string currentSortLabel: {
                                        switch (backend.sortMode) {
                                        case "recent": return qsTr("Recent")
                                        case "protocol": return qsTr("Protocol")
                                        case "group": return qsTr("Group")
                                        default: return qsTr("Name")
                                        }
                                    }
                                    Layout.alignment: Qt.AlignVCenter
                                    implicitWidth: theme.spacePx(32)
                                    implicitHeight: theme.spacePx(32)
                                    topInset: 0
                                    bottomInset: 0
                                    padding: 0
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.NoFocus
                                    Accessible.name: currentSortLabel
                                    ToolTip.visible: hovered && !sortMenu.opened
                                    ToolTip.text: currentSortLabel
                                    onClicked: sortMenu.open()
                                    background: Rectangle {
                                        radius: Math.min(4, theme.radius)
                                        color: sortBtn.down ? win.pressedBg : ((sortBtn.hovered || sortMenu.opened) ? win.hoverBg : "transparent")
                                    }
                                    contentItem: Item {
                                        IconGlyph {
                                            anchors.centerIn: parent
                                            name: sortBtn.currentSortIcon
                                            size: 13
                                            color: sortMenu.opened ? theme.accent : theme.foreground
                                        }
                                    }

                                    Menu {
                                        id: sortMenu
                                        y: sortBtn.height + 4
                                        x: sortBtn.width - width
                                        width: 176
                                        padding: 4
                                        Material.roundedScale: theme.radius
                                        background: Rectangle {
                                            color: win.panelColor
                                            border.color: win.borderColor
                                            border.width: 1
                                            radius: Math.min(8, theme.radius)
                                        }

                                        Repeater {
                                            model: [
                                                { value: "name", label: qsTr("Name"), icon: "arrow-up-down" },
                                                { value: "recent", label: qsTr("Recent"), icon: "clock" },
                                                { value: "protocol", label: qsTr("Protocol"), icon: "layers" },
                                                { value: "group", label: qsTr("Group"), icon: "folder" }
                                            ]
                                            delegate: MenuItem {
                                                required property var modelData
                                                readonly property bool active: backend.sortMode === modelData.value
                                                width: parent.width
                                                height: 34
                                                onTriggered: backend.setSortMode(modelData.value)
                                                contentItem: RowLayout {
                                                    spacing: 8
                                                    IconGlyph {
                                                        name: modelData.icon
                                                        size: 13
                                                        color: active ? theme.accent : win.mutedColor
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
                                    }
                                }

                                Button {
                                    id: winNewHostBtn
                                    objectName: win.isWin ? "newButton" : ""
                                    visible: win.isWin
                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.leftMargin: 2
                                    implicitHeight: theme.spacePx(32)
                                    implicitWidth: win.ultraCompactCenter ? theme.spacePx(32) : (winNewHostRow.implicitWidth + 20)
                                    topInset: 0
                                    bottomInset: 0
                                    verticalPadding: 0
                                    leftPadding: win.ultraCompactCenter ? 0 : 10
                                    rightPadding: win.ultraCompactCenter ? 0 : 10
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.NoFocus
                                    Accessible.name: qsTr("New host")
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("New host")
                                    onClicked: connectionDialog.openNew(backend.groupFilter)
                                    background: Rectangle {
                                        color: winNewHostBtn.down
                                            ? (theme.light ? Qt.darker(theme.accent, 1.16) : Qt.darker(theme.accent, 1.12))
                                            : (winNewHostBtn.hovered
                                                ? (theme.light ? Qt.darker(theme.accent, 1.08) : Qt.lighter(theme.accent, 1.08))
                                                : theme.accent)
                                        radius: Math.min(4, theme.radius)
                                        border.width: 1
                                        border.color: theme.light ? Qt.rgba(0, 0, 0, 0.08) : Qt.rgba(255, 255, 255, 0.10)
                                    }
                                    contentItem: RowLayout {
                                        id: winNewHostRow
                                        spacing: 5
                                        Item { Layout.fillWidth: true }
                                        IconGlyph {
                                            name: "plus"
                                            size: 13
                                            color: theme.accentForeground
                                            Layout.alignment: Qt.AlignVCenter
                                        }
                                        Label {
                                            visible: !win.ultraCompactCenter
                                            text: qsTr("New host")
                                            font.pixelSize: theme.fontPx(11.5)
                                            font.bold: true
                                            color: theme.accentForeground
                                            Layout.alignment: Qt.AlignVCenter
                                        }
                                        Item { Layout.fillWidth: true }
                                    }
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

                            // Inline missing-client banner for the selected host.
                            Rectangle {
                                objectName: "inspectorMissingToolBanner"
                                Layout.fillWidth: true
                                visible: win.hasSelection && backend.availableTools[win.selected.protocol || "ssh"] === false
                                implicitHeight: missingToolRow.implicitHeight + 14
                                radius: Math.min(6, theme.radius)
                                color: Qt.rgba(win.warnColor.r, win.warnColor.g, win.warnColor.b, theme.light ? 0.10 : 0.14)
                                border.width: 1
                                border.color: Qt.rgba(win.warnColor.r, win.warnColor.g, win.warnColor.b, 0.35)

                                RowLayout {
                                    id: missingToolRow
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    spacing: 8

                                    IconGlyph {
                                        name: "alert"
                                        size: 13
                                        color: win.warnColor
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Required client for %1 is not installed.").arg((win.selected.protocol || "ssh").toUpperCase())
                                        font.pixelSize: theme.fontPx(11)
                                        color: theme.foreground
                                        elide: Text.ElideRight
                                    }

                                    Button {
                                        objectName: "inspectorInstallButton"
                                        visible: backend.installPackageForProtocol(win.selected.protocol || "") !== ""
                                        implicitHeight: 26
                                        topInset: 0
                                        bottomInset: 0
                                        leftPadding: 10
                                        rightPadding: 10
                                        Material.roundedScale: theme.radius
                                        onClicked: backend.installClientForProtocol(win.selected.protocol || "")
                                        background: Rectangle {
                                            color: win.warnColor
                                            radius: Math.min(5, theme.radius)
                                        }
                                        contentItem: Label {
                                            text: qsTr("Install %1").arg(backend.installPackageForProtocol(win.selected.protocol || ""))
                                            font.pixelSize: theme.fontPx(11)
                                            font.bold: true
                                            color: "#141416"
                                        }
                                    }
                                }
                            }

                            HostListPane {
                                id: hostsPane
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                presentation: win
                                dragProxy: hostDragProxy
                                onGroupMenuRequested: (path, count, anchor, x, y) => groupContextMenu.openFor(path, count, anchor, x, y)
                                onNewHostRequested: group => connectionDialog.openNew(group)
                                onNewGroupRequested: group => groupDialog.openCreate(group, true)
                                onImportRequested: importExportPopup.openImport()
                                onEditHostRequested: host => connectionDialog.openEdit(host)
                                onMoveHostRequested: host => folderPickerDialog.openForHost(host.id, host.name, host.group)
                                onMoveHostsRequested: ids => folderPickerDialog.openForHosts(ids)
                                onDeleteHostsRequested: ids => backend.deleteConnections(ids)
                                onDeleteHostRequested: host => deleteDialog.openForHost(host)
                            }
                        }
                    }

                    // Page 1: Centralized Credentials list.
                    Item {
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: win.ultraCompactCenter ? 10 : 16
                            spacing: 12

                            RowLayout {
                                visible: !win.isWin
                                Layout.fillWidth: true
                                spacing: 8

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

                                Button {
                                    id: newCredBtn
                                    Layout.preferredHeight: theme.spacePx(40)
                                    implicitWidth: win.ultraCompactCenter ? theme.spacePx(40) : (newCredBtnRow.implicitWidth + 24)
                                    topInset: 0
                                    bottomInset: 0
                                    verticalPadding: 0
                                    leftPadding: win.ultraCompactCenter ? 0 : 12
                                    rightPadding: win.ultraCompactCenter ? 0 : 12
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.NoFocus
                                    Accessible.name: qsTr("New credential")
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("New credential")
                                    onClicked: credentialDialog.openNew()
                                    background: Rectangle {
                                        color: newCredBtn.down
                                            ? (theme.light ? Qt.darker(theme.accent, 1.16) : Qt.darker(theme.accent, 1.12))
                                            : (newCredBtn.hovered
                                                ? (theme.light ? Qt.darker(theme.accent, 1.08) : Qt.lighter(theme.accent, 1.08))
                                                : theme.accent)
                                        radius: Math.min(win.isWin ? 4 : 6, theme.radius)
                                        border.width: win.isWin ? 1 : 0
                                        border.color: theme.light ? Qt.rgba(0, 0, 0, 0.08) : Qt.rgba(255, 255, 255, 0.10)
                                    }
                                    contentItem: RowLayout {
                                        id: newCredBtnRow
                                        spacing: 6
                                        Item { Layout.fillWidth: true }
                                        IconGlyph {
                                            name: "plus"
                                            size: 14
                                            color: theme.accentForeground
                                            Layout.alignment: Qt.AlignVCenter
                                        }
                                        Label {
                                            visible: !win.ultraCompactCenter
                                            text: qsTr("New credential")
                                            font.pixelSize: theme.fontPx(12)
                                            font.bold: true
                                            color: theme.accentForeground
                                            Layout.alignment: Qt.AlignVCenter
                                        }
                                        Item { Layout.fillWidth: true }
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: win.ultraCompactCenter ? 6 : 8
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
                                Button {
                                    id: winNewCredBtn
                                    visible: win.isWin
                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.leftMargin: 2
                                    implicitHeight: theme.spacePx(32)
                                    implicitWidth: win.ultraCompactCenter ? theme.spacePx(32) : (winNewCredRow.implicitWidth + 20)
                                    topInset: 0
                                    bottomInset: 0
                                    verticalPadding: 0
                                    leftPadding: win.ultraCompactCenter ? 0 : 10
                                    rightPadding: win.ultraCompactCenter ? 0 : 10
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.NoFocus
                                    Accessible.name: qsTr("New credential")
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("New credential")
                                    onClicked: credentialDialog.openNew()
                                    background: Rectangle {
                                        color: winNewCredBtn.down
                                            ? (theme.light ? Qt.darker(theme.accent, 1.16) : Qt.darker(theme.accent, 1.12))
                                            : (winNewCredBtn.hovered
                                                ? (theme.light ? Qt.darker(theme.accent, 1.08) : Qt.lighter(theme.accent, 1.08))
                                                : theme.accent)
                                        radius: Math.min(4, theme.radius)
                                        border.width: 1
                                        border.color: theme.light ? Qt.rgba(0, 0, 0, 0.08) : Qt.rgba(255, 255, 255, 0.10)
                                    }
                                    contentItem: RowLayout {
                                        id: winNewCredRow
                                        spacing: 5
                                        Item { Layout.fillWidth: true }
                                        IconGlyph {
                                            name: "plus"
                                            size: 13
                                            color: theme.accentForeground
                                            Layout.alignment: Qt.AlignVCenter
                                        }
                                        Label {
                                            visible: !win.ultraCompactCenter
                                            text: qsTr("New credential")
                                            font.pixelSize: theme.fontPx(11.5)
                                            font.bold: true
                                            color: theme.accentForeground
                                            Layout.alignment: Qt.AlignVCenter
                                        }
                                        Item { Layout.fillWidth: true }
                                    }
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
                                        id: credRowRect
                                        required property var modelData
                                        readonly property bool selectedRow: modelData.id === backend.selectedCredentialId
                                        readonly property bool showCredActions: cRowHover.hovered || selectedRow
                                        width: ListView.view.width
                                        height: Math.max(theme.spacePx(46), credRowCol.implicitHeight + 10)
                                        radius: Math.min(6, theme.radius)
                                        color: selectedRow
                                            ? win.selectionColor
                                            : (cRowMouse.containsMouse ? win.hoverBg : "transparent")
                                        border.width: 0

                                        HoverHandler { id: cRowHover }

                                        MouseArea {
                                            cursorShape: Qt.PointingHandCursor
                                            id: cRowMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            onClicked: backend.setSelectedCredentialId(modelData.id)
                                            onDoubleClicked: credentialDialog.openEdit(modelData)
                                        }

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
                                            z: 1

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

                                            // Inline credential actions (hover or selected).
                                            Row {
                                                visible: credRowRect.showCredActions && !win.ultraCompactCenter
                                                spacing: 2
                                                Layout.alignment: Qt.AlignVCenter
                                                z: 2

                                                Rectangle {
                                                    width: 24
                                                    height: 24
                                                    radius: Math.min(5, theme.radius)
                                                    color: cEditMouse.containsMouse ? win.hoverBg : "transparent"
                                                    IconGlyph { anchors.centerIn: parent; name: "edit"; size: 12; color: cEditMouse.containsMouse ? theme.foreground : win.mutedColor }
                                                    MouseArea {
                                                        id: cEditMouse
                                                        anchors.fill: parent
                                                        hoverEnabled: true
                                                        cursorShape: Qt.PointingHandCursor
                                                        onClicked: credentialDialog.openEdit(modelData)
                                                    }
                                                    ToolTip.visible: cEditMouse.containsMouse
                                                    ToolTip.text: qsTr("Edit")
                                                }

                                                Rectangle {
                                                    width: 24
                                                    height: 24
                                                    radius: Math.min(5, theme.radius)
                                                    color: cDupMouse.containsMouse ? win.hoverBg : "transparent"
                                                    IconGlyph { anchors.centerIn: parent; name: "duplicate"; size: 12; color: cDupMouse.containsMouse ? theme.foreground : win.mutedColor }
                                                    MouseArea {
                                                        id: cDupMouse
                                                        anchors.fill: parent
                                                        hoverEnabled: true
                                                        cursorShape: Qt.PointingHandCursor
                                                        onClicked: backend.duplicateCredential(modelData.id)
                                                    }
                                                    ToolTip.visible: cDupMouse.containsMouse
                                                    ToolTip.text: qsTr("Duplicate")
                                                }

                                                Rectangle {
                                                    width: 24
                                                    height: 24
                                                    radius: Math.min(5, theme.radius)
                                                    color: cDelMouse.containsMouse ? Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.14) : "transparent"
                                                    IconGlyph { anchors.centerIn: parent; name: "trash"; size: 12; color: cDelMouse.containsMouse ? win.dangerColor : win.mutedColor }
                                                    MouseArea {
                                                        id: cDelMouse
                                                        anchors.fill: parent
                                                        hoverEnabled: true
                                                        cursorShape: Qt.PointingHandCursor
                                                        onClicked: deleteDialog.openForCredential(modelData)
                                                    }
                                                    ToolTip.visible: cDelMouse.containsMouse
                                                    ToolTip.text: qsTr("Delete")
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
                                        text: backend.credentialSearchQuery !== ""
                                            ? qsTr("No matching credentials")
                                            : qsTr("No credentials yet")
                                        font.pixelSize: theme.fontPx(15)
                                        font.bold: true
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        wrapMode: Text.Wrap
                                        color: win.mutedColor
                                        font.pixelSize: theme.fontPx(12)
                                        text: backend.credentialSearchQuery !== ""
                                            ? qsTr("Try clearing or adjusting the search filter.")
                                            : qsTr("Create reusable SSH keys or keyring-backed accounts and share them across hosts and groups.")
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
            }
        }

        // Floating status / error toast (replaces the removed bottom status bar).
        property string lastToastText: ""
        property bool toastDismissed: false

        Timer {
            id: toastTimer
            interval: 3500
            repeat: false
            onTriggered: rootItem.toastDismissed = true
        }

        Connections {
            target: backend
            function onStatusChanged() {
                if (backend.statusMessage !== "") {
                    rootItem.lastToastText = backend.statusMessage
                    rootItem.toastDismissed = false
                    if (!backend.statusIsError)
                        toastTimer.restart()
                    else
                        toastTimer.stop()
                } else {
                    toastTimer.stop()
                }
            }
        }

        Rectangle {
            id: statusToast
            objectName: "statusToast"
            z: 80
            visible: backend.statusMessage !== "" && !rootItem.toastDismissed
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: 16
            anchors.bottomMargin: 16
            width: Math.min(toastRow.implicitWidth + 24, Math.max(220, parent.width - 32))
            implicitHeight: Math.max(36, toastRow.implicitHeight + 14)
            radius: Math.min(8, theme.radius)
            color: win.panelColor
            border.width: 1
            border.color: backend.statusIsError
                ? Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.55)
                : win.borderColor

            RowLayout {
                id: toastRow
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 8
                spacing: 8

                IconGlyph {
                    visible: backend.statusIsError
                    name: "alert"
                    size: 13
                    color: win.dangerColor
                    Layout.alignment: Qt.AlignVCenter
                }

                Label {
                    Layout.fillWidth: true
                    text: backend.statusMessage
                    font.pixelSize: theme.fontPx(11)
                    color: backend.statusIsError ? win.dangerColor : theme.foreground
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }

                Rectangle {
                    width: 22
                    height: 22
                    radius: Math.min(4, theme.radius)
                    color: toastCloseMouse.containsMouse ? win.hoverBg : "transparent"
                    Layout.alignment: Qt.AlignVCenter
                    IconGlyph {
                        anchors.centerIn: parent
                        name: "x"
                        size: 11
                        color: win.mutedColor
                    }
                    MouseArea {
                        id: toastCloseMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            toastTimer.stop()
                            rootItem.toastDismissed = true
                        }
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

    WorkspacePicker {
        id: workspacePopup
        parent: win.contentItem
        presentation: win
        anchorItem: wsSwitcher
        onEditRequested: workspace => workspaceDialog.openEdit(workspace)
        onImportRequested: importExportPopup.openImport()
        onExportRequested: importExportPopup.openExport()
        onRemoveRequested: (workspace, linked) => {
            if (linked)
                deleteDialog.openForUnlinkWorkspace(workspace)
            else
                deleteDialog.openForWorkspace(workspace)
        }
        onCreateRequested: workspaceDialog.openNew()
    }

    // Group default credential dialog.
    Dialog {
        id: groupCredDialog
        objectName: "groupCredDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        Overlay.modal: Rectangle { color: theme.light ? Qt.rgba(0, 0, 0, 0.30) : Qt.rgba(0, 0, 0, 0.58) }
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
        Overlay.modal: Rectangle { color: theme.light ? Qt.rgba(0, 0, 0, 0.30) : Qt.rgba(0, 0, 0, 0.58) }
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
        id: groupContextMenu
        objectName: "groupContextMenu"
        parent: Overlay.overlay
        property string groupPath: ""
        property int hostCount: 0
        width: 210
        padding: 4
        modal: true
        Overlay.modal: Rectangle { color: "transparent" }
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
        Overlay.modal: Rectangle { color: theme.light ? Qt.rgba(0, 0, 0, 0.30) : Qt.rgba(0, 0, 0, 0.58) }
        padding: 22
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
            border.width: 1
            radius: theme.radius
        }
        title: deleteKind === "unlink"
            ? qsTr("Unlink workspace")
            : (deleteKind === "workspace"
               ? qsTr("Delete workspace")
               : (deleteKind === "credential"
                  ? qsTr("Delete credential")
                  : (deleteKind === "group" ? qsTr("Delete folder") : qsTr("Delete host"))))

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
