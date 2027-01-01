import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dlg
    objectName: "discoverDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    Overlay.modal: Rectangle { color: theme.light ? Qt.rgba(0, 0, 0, 0.30) : Qt.rgba(0, 0, 0, 0.58) }
    padding: 0
    width: Overlay.overlay ? Math.min(theme.spacePx(760), Math.max(theme.spacePx(540), Overlay.overlay.width - 56)) : theme.spacePx(740)
    height: Overlay.overlay ? Math.min(theme.spacePx(600), Math.max(theme.spacePx(440), Overlay.overlay.height - 64)) : theme.spacePx(560)
    Material.roundedScale: theme.radius
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection || theme.foreground
        border.width: 1
        radius: theme.radius
    }

    readonly property var disc: backend.discovery
    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color borderColor: theme.colors.selection || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.16)
    readonly property color dividerColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.08 : 0.10)
    readonly property color panelColor: theme.colors.lighter_background || theme.background
    readonly property color subtleBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.05 : 0.07)
    readonly property color hoverBg: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.08 : 0.11)
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.66 : 0.62)
    readonly property color okColor: theme.colors.green || "#4ec970"
    readonly property color warnColor: theme.colors.orange || "#e0a546"
    readonly property color errColor: theme.colors.red || "#e06c75"

    // Navigation & lightweight noise filters.
    property string activeTab: "to_add" // to_add | saved | hidden
    property string protocolFilter: "all" // all | ssh | rdp | vnc | web
    property string categoryFilter: "all" // all | no_noise | infra
    property string resultSearch: ""

    // Selection & destination folder.
    property var selectedIps: ({})
    property int selectedCount: 0
    property string targetGroup: ""
    property var groupOptions: []
    property bool creatingFolder: false

    // Transient UI banners.
    property string pendingConfirmCidr: ""
    property int pendingConfirmCount: 0
    property string feedbackBanner: ""

    readonly property int toAddCount: disc ? (disc.newCount + disc.extraPortCount) : 0
    readonly property int savedCount: disc ? disc.savedCount : 0
    readonly property int hiddenCount: disc ? disc.hiddenCount : 0
    readonly property bool hasActiveFilter: protocolFilter !== "all" || categoryFilter !== "all" || resultSearch.trim() !== ""

    readonly property var tabResults: {
        const list = disc ? disc.results : []
        const out = []
        for (let i = 0; i < list.length; ++i) {
            const st = list[i].status
            if (activeTab === "to_add" && (st === "new" || st === "extra_port"))
                out.push(list[i])
            else if (activeTab === "saved" && st === "saved")
                out.push(list[i])
            else if (activeTab === "hidden" && st === "hidden")
                out.push(list[i])
        }
        return out
    }

    readonly property var filteredResults: {
        const list = tabResults
        const q = resultSearch.trim().toLowerCase()
        const out = []
        for (let i = 0; i < list.length; ++i) {
            const r = list[i]
            if (protocolFilter !== "all") {
                const protos = (r.status === "extra_port") ? (r.extraProtocols || []) : (r.uplinkProtocols || [])
                if (protos.indexOf(protocolFilter) < 0)
                    continue
            }
            if (categoryFilter === "no_noise" && isNoiseDevice(r))
                continue
            if (categoryFilter === "infra" && !isInfraDevice(r))
                continue
            if (q !== "") {
                const hay = [
                    r.name || "",
                    r.matchedHostName || "",
                    r.ip || "",
                    r.vendor || "",
                    r.hostname || "",
                    r.deviceType || "",
                    (r.uplinkProtocols || []).join(" ")
                ].join(" ").toLowerCase()
                if (hay.indexOf(q) < 0)
                    continue
            }
            out.push(r)
        }
        return out
    }

    readonly property var savedEnrichCandidates: {
        const list = disc ? disc.results : []
        const out = []
        for (let i = 0; i < list.length; ++i) {
            if (list[i].status === "saved" && list[i].canEnrich) {
                const cands = list[i].enrichCandidates || []
                for (let j = 0; j < cands.length; ++j)
                    out.push(cands[j])
            }
        }
        return out
    }

    readonly property int selectedNewDeviceCount: {
        const rows = selectedRows()
        let n = 0
        for (let i = 0; i < rows.length; ++i) {
            if (rows[i].status === "new")
                n++
        }
        return n
    }

    function isNoiseDevice(r) {
        const dt = r.deviceType || ""
        if (dt === "printer" || dt === "camera" || dt === "industrial" || dt === "ups")
            return true
        const hay = ((r.name || "") + " " + (r.hostname || "") + " " + (r.vendor || "")).toLowerCase()
        return hay.indexOf("chromecast") >= 0 || hay.indexOf("soggiorno-tv") >= 0
            || hay.indexOf("-tv") >= 0 || hay.indexOf("miele-") >= 0
            || hay.indexOf("philips hue") >= 0
    }

    function isInfraDevice(r) {
        const dt = r.deviceType || ""
        return dt === "server" || dt === "hypervisor" || dt === "router" || dt === "switch"
            || dt === "firewall" || dt === "ap" || dt === "network" || dt === "storage"
            || dt === "container" || dt === "database" || dt === "cloud"
    }

    function iconForType(type) {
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
        default: return "server"
        }
    }

    function refreshGroupOptions() {
        const items = [{ path: "", label: qsTr("Top level") }]
        for (let i = 0; i < backend.groups.length; ++i) {
            const g = backend.groups[i]
            const indent = "   ".repeat(g.depth)
            const branch = g.depth > 0 ? "└ " : ""
            items.push({ path: g.path, label: indent + branch + g.label })
        }
        groupOptions = items
    }

    function groupIndex(path) {
        for (let i = 0; i < groupOptions.length; ++i) {
            if (groupOptions[i].path === (path || ""))
                return i
        }
        return 0
    }

    function openDialog() {
        if (disc) {
            disc.refreshLocalSubnets()
            disc.clearError()
            extPortsCheck.checked = disc.extendedPorts
            customPortsField.text = disc.customPortsText
            const cur = subnetField.text.trim()
            if ((cur === "" || cur.endsWith("/32")) && disc.localSubnets.length > 0)
                subnetField.text = disc.localSubnets[0].cidr
        }
        pendingConfirmCidr = ""
        pendingConfirmCount = 0
        feedbackBanner = ""
        creatingFolder = false
        refreshGroupOptions()
        const activeGrp = (backend.groupFilter && !backend.groupFilter.startsWith("__")) ? backend.groupFilter : ""
        targetGroup = activeGrp
        groupBox.currentIndex = groupIndex(activeGrp)
        if (activeTab === "hidden" && hiddenCount === 0)
            activeTab = "to_add"
        recomputeSelectedCount()
        open()
    }

    function openForHosts(targets) {
        if (disc) {
            disc.refreshLocalSubnets()
            disc.clearError()
            extPortsCheck.checked = disc.extendedPorts
            customPortsField.text = disc.customPortsText
        }
        pendingConfirmCidr = ""
        pendingConfirmCount = 0
        feedbackBanner = ""
        creatingFolder = false
        clearSelection()
        refreshGroupOptions()
        const activeGrp = (backend.groupFilter && !backend.groupFilter.startsWith("__")) ? backend.groupFilter : ""
        targetGroup = activeGrp
        groupBox.currentIndex = groupIndex(activeGrp)
        activeTab = "to_add"
        open()
        if (disc && targets && targets.length > 0)
            disc.startScanTargets(targets, false)
    }

    function resetFilters() {
        protocolFilter = "all"
        categoryFilter = "all"
        resultSearch = ""
        resultSearchField.text = ""
    }

    function recomputeSelectedCount() {
        const list = disc ? disc.results : []
        let count = 0
        for (let i = 0; i < list.length; ++i) {
            if (selectedIps[list[i].ip])
                count++
        }
        selectedCount = count
    }

    function isSelected(ip) {
        return !!selectedIps[ip]
    }

    function toggleSelected(ip) {
        const next = Object.assign({}, selectedIps)
        if (next[ip])
            delete next[ip]
        else
            next[ip] = true
        selectedIps = next
        recomputeSelectedCount()
    }

    function selectAllVisible() {
        const rows = filteredResults
        const next = Object.assign({}, selectedIps)
        for (let i = 0; i < rows.length; ++i) {
            if (activeTab === "to_add" ? !!rows[i].canImport : (activeTab === "hidden"))
                next[rows[i].ip] = true
        }
        selectedIps = next
        recomputeSelectedCount()
    }

    function clearSelection() {
        selectedIps = ({})
        selectedCount = 0
    }

    function selectedRows() {
        const list = disc ? disc.results : []
        const out = []
        for (let i = 0; i < list.length; ++i) {
            if (selectedIps[list[i].ip])
                out.push(list[i])
        }
        return out
    }

    function selectedImportableCount() {
        const rows = selectedRows()
        let n = 0
        for (let i = 0; i < rows.length; ++i) {
            if (rows[i].status === "new" || rows[i].status === "extra_port")
                n += (rows[i].importCandidates || []).length
        }
        return n
    }

    function triggerScan(confirmed) {
        if (!disc)
            return
        if (disc.scanning) {
            disc.stopScan()
            return
        }
        const raw = subnetField.text.trim()
        const preview = disc.previewCidr(raw)
        if (!preview.valid) {
            pendingConfirmCidr = ""
            pendingConfirmCount = 0
            disc.startScan(raw, extPortsCheck.checked, customPortsField.text)
            return
        }
        if (!confirmed && preview.needsConfirm) {
            pendingConfirmCidr = preview.normalizedCidr
            pendingConfirmCount = preview.hostCount
            return
        }
        pendingConfirmCidr = ""
        pendingConfirmCount = 0
        feedbackBanner = ""
        clearSelection()
        if (activeTab === "hidden")
            activeTab = "to_add"
        disc.startScan(raw, extPortsCheck.checked, customPortsField.text)
    }

    function addSelected() {
        const rows = selectedRows()
        const entries = []
        for (let i = 0; i < rows.length; ++i) {
            const r = rows[i]
            if (r.status !== "new" && r.status !== "extra_port")
                continue
            const cands = r.importCandidates || []
            const grp = (r.status === "extra_port" && r.matchedHostGroup !== undefined)
                ? r.matchedHostGroup
                : targetGroup
            for (let j = 0; j < cands.length; ++j) {
                const entry = Object.assign({}, cands[j])
                entry.group = grp
                entries.push(entry)
            }
        }
        if (entries.length === 0)
            return
        const added = backend.importDiscoveredHosts(entries, targetGroup)
        if (added > 0) {
            clearSelection()
            if (toAddCount === 0) {
                if (targetGroup !== "")
                    backend.setGroupFilter(targetGroup)
                close()
            } else {
                feedbackBanner = qsTr("Added %Ln hosts", "", added)
            }
        }
    }

    function updateAllSaved() {
        const cands = savedEnrichCandidates
        if (cands.length === 0)
            return
        const count = backend.enrichDiscoveredHosts(cands)
        if (count > 0)
            feedbackBanner = qsTr("Enriched %Ln hosts", "", count)
    }

    function toggleIgnoreSelected(ignore) {
        if (!disc)
            return
        const rows = selectedRows()
        for (let i = 0; i < rows.length; ++i)
            disc.setHostIgnored(rows[i].ip, rows[i].mac, ignore)
        clearSelection()
        if (activeTab === "hidden" && hiddenCount === 0)
            activeTab = "to_add"
    }

    function createInlineFolder() {
        const name = newFolderField.text.trim()
        if (name === "") {
            newFolderField.forceActiveFocus()
            return
        }
        const created = backend.createGroup(targetGroup, name)
        if (created !== "") {
            refreshGroupOptions()
            targetGroup = created
            groupBox.currentIndex = groupIndex(created)
            newFolderField.text = ""
            creatingFolder = false
        }
    }

    function rowTooltipText(r) {
        const parts = []
        if (r.deviceType)
            parts.push(r.deviceType)
        if (r.vendor)
            parts.push(r.vendor)
        if (r.portSummary)
            parts.push(r.portSummary)
        if (r.mac)
            parts.push(r.mac)
        if (r.evidenceText)
            parts.push(r.evidenceText)
        return parts.join(" · ")
    }

    Connections {
        target: dlg.disc
        function onResultsChanged() {
            dlg.recomputeSelectedCount()
        }
    }

    onOpened: subnetField.forceActiveFocus()

    contentItem: ColumnLayout {
        spacing: 0
        LayoutMirroring.enabled: dlg.rightToLeft
        LayoutMirroring.childrenInherit: true

        // ── Header ──────────────────────────────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: theme.spacePx(20)
            Layout.rightMargin: theme.spacePx(14)
            Layout.topMargin: theme.spacePx(14)
            Layout.bottomMargin: theme.spacePx(12)
            spacing: theme.spacePx(10)

            IconGlyph { name: "radar"; size: 17; color: theme.accent; Layout.alignment: Qt.AlignVCenter }

            Label {
                Layout.fillWidth: true
                text: qsTr("Discover hosts")
                font.pixelSize: theme.fontPx(15)
                font.bold: true
            }

            Button {
                flat: true
                implicitWidth: theme.spacePx(30)
                implicitHeight: theme.spacePx(30)
                padding: 0; leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                leftInset: 0; rightInset: 0; topInset: 0; bottomInset: 0
                focusPolicy: Qt.NoFocus
                Accessible.name: qsTr("Close")
                onClicked: dlg.close()
                background: Rectangle {
                    implicitWidth: theme.spacePx(30)
                    implicitHeight: theme.spacePx(30)
                    radius: Math.min(4, theme.radius)
                    color: parent.down ? dlg.hoverBg : (parent.hovered ? dlg.subtleBg : "transparent")
                }
                contentItem: Item {
                    IconGlyph { anchors.centerIn: parent; name: "x"; size: 14; color: theme.foreground }
                }
            }
        }

        // ── Minimal scan bar ────────────────────────────────────────────────
        ColumnLayout {
            Layout.fillWidth: true
            Layout.leftMargin: theme.spacePx(20)
            Layout.rightMargin: theme.spacePx(20)
            Layout.bottomMargin: theme.spacePx(12)
            spacing: theme.spacePx(8)

            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spacePx(8)

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: theme.spacePx(36)
                    radius: Math.min(6, theme.radius)
                    color: dlg.panelColor
                    border.width: subnetField.activeFocus ? 1.5 : 1
                    border.color: subnetField.activeFocus ? theme.accent : dlg.borderColor

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 4
                        spacing: 4

                        TextInput {
                            id: subnetField
                            objectName: "discoverSubnetField"
                            Layout.fillWidth: true
                            color: theme.foreground
                            selectionColor: theme.colors.selection || theme.accent
                            selectedTextColor: theme.foreground
                            selectByMouse: true
                            font.family: theme.monoFont
                            font.pixelSize: theme.fontPx(12.5)
                            verticalAlignment: TextInput.AlignVCenter
                            clip: true
                            enabled: !(dlg.disc && dlg.disc.scanning)
                            onAccepted: dlg.triggerScan(false)
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: subnetField.text === ""
                                text: "192.168.10.0/24"
                                font.family: theme.monoFont
                                font.pixelSize: theme.fontPx(12)
                                color: dlg.mutedColor
                            }
                        }

                        Button {
                            id: subnetPickerBtn
                            visible: dlg.disc && dlg.disc.localSubnets.length > 0
                            enabled: !(dlg.disc && dlg.disc.scanning)
                            flat: true
                            implicitWidth: theme.spacePx(26)
                            implicitHeight: theme.spacePx(26)
                            padding: 0; leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                            leftInset: 0; rightInset: 0; topInset: 0; bottomInset: 0
                            focusPolicy: Qt.NoFocus
                            Accessible.name: qsTr("Detected local subnets")
                            onClicked: subnetMenu.open()
                            background: Rectangle {
                                implicitWidth: theme.spacePx(26)
                                implicitHeight: theme.spacePx(26)
                                radius: Math.min(4, theme.radius)
                                color: subnetPickerBtn.hovered ? dlg.subtleBg : "transparent"
                            }
                            contentItem: Item {
                                IconGlyph { anchors.centerIn: parent; name: "chevron-down"; size: 13; color: dlg.mutedColor }
                            }
                            Menu {
                                id: subnetMenu
                                y: subnetPickerBtn.height + 4
                                x: subnetPickerBtn.width - width
                                width: 260
                                padding: 4
                                background: Rectangle {
                                    color: dlg.panelColor
                                    border.color: dlg.borderColor
                                    border.width: 1
                                    radius: Math.min(6, theme.radius)
                                }
                                Repeater {
                                    model: dlg.disc ? dlg.disc.localSubnets : []
                                    delegate: MenuItem {
                                        required property var modelData
                                        width: parent.width
                                        height: 32
                                        onTriggered: subnetField.text = modelData.cidr
                                        contentItem: Label {
                                            text: modelData.label
                                            font.family: theme.monoFont
                                            font.pixelSize: theme.fontPx(11.5)
                                            color: theme.foreground
                                            elide: Text.ElideRight
                                            verticalAlignment: Text.AlignVCenter
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                Button {
                    id: scanBtn
                    objectName: "discoverScanButton"
                    Layout.preferredHeight: theme.spacePx(36)
                    implicitWidth: Math.max(theme.spacePx(88), scanBtnRow.implicitWidth + 22)
                    topInset: 0; bottomInset: 0; verticalPadding: 0; leftPadding: 11; rightPadding: 11
                    focusPolicy: Qt.NoFocus
                    onClicked: dlg.triggerScan(false)
                    background: Rectangle {
                        radius: Math.min(6, theme.radius)
                        color: (dlg.disc && dlg.disc.scanning)
                            ? Qt.rgba(dlg.errColor.r, dlg.errColor.g, dlg.errColor.b, 0.16)
                            : (scanBtn.down ? Qt.darker(theme.accent, 1.12) : theme.accent)
                        border.width: (dlg.disc && dlg.disc.scanning) ? 1 : 0
                        border.color: dlg.errColor
                    }
                    contentItem: RowLayout {
                        id: scanBtnRow
                        spacing: 6
                        Item { Layout.fillWidth: true }
                        IconGlyph {
                            name: (dlg.disc && dlg.disc.scanning) ? "x" : "radar"
                            size: 13
                            color: (dlg.disc && dlg.disc.scanning) ? dlg.errColor : theme.accentForeground
                        }
                        Label {
                            text: (dlg.disc && dlg.disc.scanning) ? qsTr("Stop") : qsTr("Scan")
                            font.pixelSize: theme.fontPx(12)
                            font.bold: true
                            color: (dlg.disc && dlg.disc.scanning) ? dlg.errColor : theme.accentForeground
                        }
                        Item { Layout.fillWidth: true }
                    }
                }

                // Scan options popover (extended + custom ports tucked away).
                Button {
                    id: optionsBtn
                    flat: true
                    Layout.preferredWidth: theme.spacePx(36)
                    Layout.preferredHeight: theme.spacePx(36)
                    padding: 0; leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                    leftInset: 0; rightInset: 0; topInset: 0; bottomInset: 0
                    focusPolicy: Qt.NoFocus
                    Accessible.name: qsTr("Scan options")
                    ToolTip.visible: hovered && !optionsPopup.opened
                    ToolTip.text: qsTr("Scan options")
                    onClicked: optionsPopup.opened ? optionsPopup.close() : optionsPopup.open()
                    background: Rectangle {
                        implicitWidth: theme.spacePx(36)
                        implicitHeight: theme.spacePx(36)
                        radius: Math.min(6, theme.radius)
                        color: (optionsBtn.hovered || optionsPopup.opened) ? dlg.subtleBg : "transparent"
                        border.width: 1
                        border.color: optionsPopup.opened ? theme.accent : dlg.dividerColor
                    }
                    contentItem: Item {
                        IconGlyph {
                            anchors.centerIn: parent
                            name: "settings"
                            size: 14
                            color: (extPortsCheck.checked || customPortsField.text.trim() !== "") ? theme.accent : dlg.mutedColor
                        }
                    }

                    Popup {
                        id: optionsPopup
                        y: optionsBtn.height + 6
                        x: optionsBtn.width - width
                        width: theme.spacePx(300)
                        padding: 14
                        background: Rectangle {
                            color: dlg.panelColor
                            border.color: dlg.borderColor
                            border.width: 1
                            radius: Math.min(8, theme.radius)
                        }
                        ColumnLayout {
                            width: parent.width
                            spacing: 10
                            CheckBox {
                                id: extPortsCheck
                                Layout.fillWidth: true
                                text: qsTr("Extended ports (SMB, RTSP, printer, PLC, WinBox)")
                                font.pixelSize: theme.fontPx(11.5)
                                enabled: !(dlg.disc && dlg.disc.scanning)
                                padding: 0
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Label {
                                    text: qsTr("Extra ports")
                                    font.pixelSize: theme.fontPx(11)
                                    color: dlg.mutedColor
                                }
                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: theme.spacePx(30)
                                    radius: Math.min(5, theme.radius)
                                    color: theme.background
                                    border.width: 1
                                    border.color: customPortsField.activeFocus ? theme.accent : dlg.borderColor
                                    TextInput {
                                        id: customPortsField
                                        anchors.fill: parent
                                        anchors.leftMargin: 8
                                        anchors.rightMargin: 8
                                        color: theme.foreground
                                        font.family: theme.monoFont
                                        font.pixelSize: theme.fontPx(11.5)
                                        verticalAlignment: TextInput.AlignVCenter
                                        clip: true
                                        enabled: !(dlg.disc && dlg.disc.scanning)
                                        Label {
                                            anchors.verticalCenter: parent.verticalCenter
                                            visible: customPortsField.text === ""
                                            text: "2222, 3390"
                                            font.family: theme.monoFont
                                            font.pixelSize: theme.fontPx(11)
                                            color: dlg.mutedColor
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Large subnet confirmation.
            Rectangle {
                Layout.fillWidth: true
                visible: dlg.pendingConfirmCidr !== ""
                implicitHeight: confirmRow.implicitHeight + 12
                radius: Math.min(6, theme.radius)
                color: Qt.rgba(dlg.warnColor.r, dlg.warnColor.g, dlg.warnColor.b, 0.14)
                border.width: 1
                border.color: Qt.rgba(dlg.warnColor.r, dlg.warnColor.g, dlg.warnColor.b, 0.40)
                RowLayout {
                    id: confirmRow
                    anchors.fill: parent
                    anchors.leftMargin: 12; anchors.rightMargin: 10
                    spacing: 8
                    IconGlyph { name: "alert"; size: 14; color: dlg.warnColor }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("%1 contains %2 hosts. Scanning may take longer — continue?").arg(dlg.pendingConfirmCidr).arg(dlg.pendingConfirmCount)
                        font.pixelSize: theme.fontPx(11.5)
                        wrapMode: Text.WordWrap
                    }
                    Button {
                        flat: true
                        text: qsTr("Cancel")
                        font.pixelSize: theme.fontPx(11.5)
                        onClicked: { dlg.pendingConfirmCidr = ""; dlg.pendingConfirmCount = 0 }
                    }
                    Button {
                        text: qsTr("Scan anyway")
                        font.pixelSize: theme.fontPx(11.5)
                        onClicked: dlg.triggerScan(true)
                        background: Rectangle { radius: Math.min(5, theme.radius); color: dlg.warnColor }
                        contentItem: Label {
                            text: parent.text; font.pixelSize: theme.fontPx(11.5); font.bold: true
                            color: "#111111"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }

            // Error banner.
            Rectangle {
                Layout.fillWidth: true
                visible: dlg.disc && dlg.disc.errorMessage !== ""
                implicitHeight: errRow.implicitHeight + 10
                radius: Math.min(6, theme.radius)
                color: Qt.rgba(dlg.errColor.r, dlg.errColor.g, dlg.errColor.b, 0.14)
                border.width: 1
                border.color: Qt.rgba(dlg.errColor.r, dlg.errColor.g, dlg.errColor.b, 0.40)
                RowLayout {
                    id: errRow
                    anchors.fill: parent
                    anchors.leftMargin: 12; anchors.rightMargin: 12
                    spacing: 8
                    IconGlyph { name: "alert"; size: 14; color: dlg.errColor }
                    Label {
                        Layout.fillWidth: true
                        text: dlg.disc ? dlg.disc.errorMessage : ""
                        font.pixelSize: theme.fontPx(11.5)
                        color: dlg.errColor
                        wrapMode: Text.WordWrap
                    }
                }
            }

            // Slim progress line (only while scanning).
            ColumnLayout {
                Layout.fillWidth: true
                visible: dlg.disc && dlg.disc.scanning
                spacing: 4
                Rectangle {
                    Layout.fillWidth: true
                    height: 3
                    radius: 1.5
                    color: dlg.subtleBg
                    Rectangle {
                        height: parent.height
                        radius: 1.5
                        color: theme.accent
                        width: (dlg.disc && dlg.disc.totalTargets > 0)
                            ? parent.width * Math.min(1, dlg.disc.scannedTargets / dlg.disc.totalTargets)
                            : 0
                        Behavior on width { NumberAnimation { duration: 100 } }
                    }
                }
                Label {
                    font.pixelSize: theme.fontPx(10.5)
                    color: dlg.mutedColor
                    text: dlg.disc
                        ? qsTr("Scanning %1 · %2/%3 hosts · %4 found")
                              .arg(dlg.disc.targetCidr)
                              .arg(dlg.disc.scannedHosts)
                              .arg(dlg.disc.totalHosts)
                              .arg(dlg.disc.foundCount)
                        : ""
                }
            }
        }

        // ── Tabs + search ───────────────────────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: theme.spacePx(20)
            Layout.rightMargin: theme.spacePx(20)
            spacing: theme.spacePx(16)

            Repeater {
                model: [
                    { key: "to_add", label: qsTr("To add"), count: dlg.toAddCount, show: true },
                    { key: "saved", label: qsTr("Saved"), count: dlg.savedCount, show: true },
                    { key: "hidden", label: qsTr("Hidden"), count: dlg.hiddenCount, show: dlg.hiddenCount > 0 || dlg.activeTab === "hidden" }
                ]
                delegate: Item {
                    required property var modelData
                    readonly property bool active: dlg.activeTab === modelData.key
                    visible: modelData.show
                    implicitWidth: tabLblRow.implicitWidth
                    implicitHeight: theme.spacePx(32)

                    RowLayout {
                        id: tabLblRow
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 5
                        Label {
                            text: modelData.label
                            font.pixelSize: theme.fontPx(12)
                            font.bold: active
                            color: active ? theme.foreground : dlg.mutedColor
                        }
                        Label {
                            text: String(modelData.count)
                            font.family: theme.monoFont
                            font.pixelSize: theme.fontPx(10.5)
                            color: active ? theme.accent : dlg.mutedColor
                        }
                    }

                    Rectangle {
                        visible: active
                        height: 2
                        color: theme.accent
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            dlg.activeTab = modelData.key
                            dlg.clearSelection()
                        }
                    }
                }
            }

            Item { Layout.fillWidth: true }

            Rectangle {
                visible: dlg.tabResults.length > 0 || dlg.resultSearch !== ""
                Layout.preferredWidth: theme.spacePx(170)
                Layout.preferredHeight: theme.spacePx(26)
                Layout.bottomMargin: 4
                radius: Math.min(5, theme.radius)
                color: dlg.panelColor
                border.width: 1
                border.color: resultSearchField.activeFocus ? theme.accent : dlg.dividerColor
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8; anchors.rightMargin: 6
                    spacing: 5
                    IconGlyph { name: "search"; size: 12; color: dlg.mutedColor }
                    TextInput {
                        id: resultSearchField
                        Layout.fillWidth: true
                        color: theme.foreground
                        font.pixelSize: theme.fontPx(11.5)
                        verticalAlignment: TextInput.AlignVCenter
                        clip: true
                        onTextChanged: dlg.resultSearch = text
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: resultSearchField.text === ""
                            text: qsTr("Filter results…")
                            font.pixelSize: theme.fontPx(11)
                            color: dlg.mutedColor
                        }
                    }
                }
            }
        }

        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: dlg.dividerColor }

        // ── Noise filter chips (protocol + smart category) ──────────────────
        RowLayout {
            visible: dlg.tabResults.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: theme.spacePx(20)
            Layout.rightMargin: theme.spacePx(20)
            Layout.topMargin: theme.spacePx(8)
            Layout.bottomMargin: theme.spacePx(6)
            spacing: theme.spacePx(5)

            Repeater {
                model: [
                    { key: "all", label: qsTr("All") },
                    { key: "ssh", label: "SSH" },
                    { key: "rdp", label: "RDP" },
                    { key: "vnc", label: "VNC" },
                    { key: "web", label: "Web" }
                ]
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool active: dlg.protocolFilter === modelData.key
                    implicitWidth: pChipLbl.implicitWidth + 14
                    implicitHeight: theme.spacePx(22)
                    radius: Math.min(11, theme.radius + 4)
                    color: active ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16) : (pMouse.containsMouse ? dlg.subtleBg : "transparent")
                    border.width: 1
                    border.color: active ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.45) : dlg.dividerColor
                    Label {
                        id: pChipLbl
                        anchors.centerIn: parent
                        text: modelData.label
                        font.pixelSize: theme.fontPx(10.5)
                        font.bold: active
                        color: active ? theme.accent : dlg.mutedColor
                    }
                    MouseArea {
                        id: pMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: dlg.protocolFilter = modelData.key
                    }
                }
            }

            Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 14; color: dlg.dividerColor; Layout.leftMargin: 3; Layout.rightMargin: 3 }

            Rectangle {
                readonly property bool active: dlg.categoryFilter === "no_noise"
                implicitWidth: noNoiseLbl.implicitWidth + 14
                implicitHeight: theme.spacePx(22)
                radius: Math.min(11, theme.radius + 4)
                color: active ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16) : (noNoiseMouse.containsMouse ? dlg.subtleBg : "transparent")
                border.width: 1
                border.color: active ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.45) : dlg.dividerColor
                Label {
                    id: noNoiseLbl
                    anchors.centerIn: parent
                    text: qsTr("Hide printers & IoT")
                    font.pixelSize: theme.fontPx(10.5)
                    font.bold: active
                    color: active ? theme.accent : dlg.mutedColor
                }
                MouseArea {
                    id: noNoiseMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: dlg.categoryFilter = (dlg.categoryFilter === "no_noise") ? "all" : "no_noise"
                }
            }

            Rectangle {
                readonly property bool active: dlg.categoryFilter === "infra"
                implicitWidth: infraLbl.implicitWidth + 14
                implicitHeight: theme.spacePx(22)
                radius: Math.min(11, theme.radius + 4)
                color: active ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16) : (infraMouse.containsMouse ? dlg.subtleBg : "transparent")
                border.width: 1
                border.color: active ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.45) : dlg.dividerColor
                Label {
                    id: infraLbl
                    anchors.centerIn: parent
                    text: qsTr("Only infra")
                    font.pixelSize: theme.fontPx(10.5)
                    font.bold: active
                    color: active ? theme.accent : dlg.mutedColor
                }
                MouseArea {
                    id: infraMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: dlg.categoryFilter = (dlg.categoryFilter === "infra") ? "all" : "infra"
                }
            }

            Item { Layout.fillWidth: true }

            Label {
                visible: dlg.hasActiveFilter
                text: qsTr("%1 of %2").arg(dlg.filteredResults.length).arg(dlg.tabResults.length)
                font.family: theme.monoFont
                font.pixelSize: theme.fontPx(10)
                color: dlg.mutedColor
            }
        }

        // ── Inline feedback banner ──────────────────────────────────────────
        Rectangle {
            visible: dlg.feedbackBanner !== ""
            Layout.fillWidth: true
            Layout.leftMargin: theme.spacePx(20)
            Layout.rightMargin: theme.spacePx(20)
            Layout.topMargin: theme.spacePx(4)
            implicitHeight: fbRow.implicitHeight + 10
            radius: Math.min(6, theme.radius)
            color: Qt.rgba(dlg.okColor.r, dlg.okColor.g, dlg.okColor.b, 0.12)
            border.width: 1
            border.color: Qt.rgba(dlg.okColor.r, dlg.okColor.g, dlg.okColor.b, 0.35)
            RowLayout {
                id: fbRow
                anchors.fill: parent
                anchors.leftMargin: 12; anchors.rightMargin: 8
                spacing: 8
                IconGlyph { name: "check"; size: 13; color: dlg.okColor }
                Label { Layout.fillWidth: true; text: dlg.feedbackBanner; font.pixelSize: theme.fontPx(11.5); font.bold: true; color: dlg.okColor }
                Button { flat: true; implicitHeight: 22; text: qsTr("Done"); font.pixelSize: theme.fontPx(11); onClicked: dlg.close() }
            }
        }

        // ── Quiet single-bar enrich action inside Saved tab ─────────────────
        Rectangle {
            visible: dlg.activeTab === "saved" && dlg.savedEnrichCandidates.length > 0 && !backend.activeWorkspaceReadOnly
            Layout.fillWidth: true
            Layout.leftMargin: theme.spacePx(20)
            Layout.rightMargin: theme.spacePx(20)
            Layout.topMargin: theme.spacePx(6)
            implicitHeight: enrBar.implicitHeight + 12
            radius: Math.min(6, theme.radius)
            color: dlg.subtleBg
            border.width: 1
            border.color: dlg.dividerColor
            RowLayout {
                id: enrBar
                anchors.fill: parent
                anchors.leftMargin: 12; anchors.rightMargin: 8
                spacing: 8
                IconGlyph { name: "activity"; size: 13; color: theme.accent }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("New details found for %Ln saved hosts", "", dlg.savedEnrichCandidates.length)
                    font.pixelSize: theme.fontPx(11.5)
                    color: theme.foreground
                }
                Button {
                    flat: true
                    implicitHeight: theme.spacePx(26)
                    implicitWidth: updAllLbl.implicitWidth + 18
                    topInset: 0; bottomInset: 0; verticalPadding: 0; leftPadding: 9; rightPadding: 9
                    onClicked: dlg.updateAllSaved()
                    background: Rectangle {
                        radius: Math.min(5, theme.radius)
                        color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)
                        border.width: 1
                        border.color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.40)
                    }
                    contentItem: Label {
                        id: updAllLbl
                        text: qsTr("Update info")
                        font.pixelSize: theme.fontPx(11.5)
                        font.bold: true
                        color: theme.accent
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }

        // ── Calm results list ───────────────────────────────────────────────
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: theme.spacePx(20)
            Layout.rightMargin: theme.spacePx(20)
            Layout.topMargin: theme.spacePx(6)
            Layout.bottomMargin: theme.spacePx(6)

            ListView {
                id: resultsList
                objectName: "discoverResultsList"
                anchors.fill: parent
                clip: true
                spacing: 2
                model: dlg.filteredResults
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                delegate: Rectangle {
                    id: rowCard
                    required property var modelData
                    readonly property bool checked: dlg.isSelected(modelData.ip)
                    readonly property bool isExtra: modelData.status === "extra_port"
                    readonly property bool isSaved: modelData.status === "saved"
                    readonly property bool isHidden: modelData.status === "hidden"
                    readonly property bool selectable: !isSaved && (isHidden || !!modelData.canImport)
                    width: resultsList.width
                    height: theme.spacePx(46)
                    radius: Math.min(6, theme.radius)
                    color: checked
                        ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, theme.light ? 0.08 : 0.14)
                        : (rowHover.hovered ? dlg.subtleBg : "transparent")

                    HoverHandler { id: rowHover }
                    ToolTip.visible: rowHover.hovered && dlg.rowTooltipText(modelData) !== ""
                    ToolTip.delay: 500
                    ToolTip.text: dlg.rowTooltipText(modelData)

                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton
                        cursorShape: rowCard.selectable ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: {
                            if (rowCard.selectable)
                                dlg.toggleSelected(modelData.ip)
                        }
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 6
                        spacing: 10

                        CheckBox {
                            visible: !rowCard.isSaved
                            checked: rowCard.checked
                            enabled: rowCard.selectable
                            padding: 0
                            onToggled: dlg.toggleSelected(modelData.ip)
                        }

                        IconGlyph {
                            visible: rowCard.isSaved
                            name: "check"
                            size: 13
                            color: dlg.okColor
                        }

                        IconGlyph {
                            name: dlg.iconForType(modelData.deviceType || "")
                            size: 15
                            color: rowCard.isSaved ? dlg.mutedColor : (modelData.deviceType ? theme.accent : dlg.mutedColor)
                            opacity: rowCard.isHidden ? 0.5 : 1.0
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Label {
                                    text: rowCard.isExtra ? (modelData.matchedHostName || modelData.name || modelData.ip) : (modelData.name || modelData.ip)
                                    font.pixelSize: theme.fontPx(12.5)
                                    font.bold: !rowCard.isSaved
                                    color: rowCard.isHidden ? dlg.mutedColor : theme.foreground
                                    elide: Text.ElideRight
                                }
                                Label {
                                    visible: rowCard.isExtra
                                    text: qsTr("+ to saved host")
                                    font.pixelSize: theme.fontPx(10.5)
                                    color: theme.accent
                                }
                                Item { Layout.fillWidth: true }
                            }

                            Label {
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                                font.family: theme.monoFont
                                font.pixelSize: theme.fontPx(10.5)
                                color: dlg.mutedColor
                                text: {
                                    const parts = [modelData.ip]
                                    if (modelData.vendor)
                                        parts.push(modelData.vendor)
                                    if (modelData.latencyMs >= 0)
                                        parts.push(qsTr("%1 ms").arg(modelData.latencyMs))
                                    return parts.join(" · ")
                                }
                            }
                        }

                        // Protocol badges (for extra_port show only the missing protocol(s) to add).
                        Row {
                            spacing: 4
                            Repeater {
                                model: rowCard.isExtra
                                    ? (modelData.extraProtocols || [])
                                    : (modelData.uplinkProtocols || [])
                                delegate: ProtocolBadge {
                                    required property string modelData
                                    protocol: modelData
                                    compact: true
                                }
                            }
                        }

                        // Quiet hover-only hide / restore button.
                        Button {
                            flat: true
                            implicitWidth: theme.spacePx(26)
                            implicitHeight: theme.spacePx(26)
                            padding: 0; leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                            leftInset: 0; rightInset: 0; topInset: 0; bottomInset: 0
                            opacity: (rowHover.hovered || rowCard.isHidden) ? 1.0 : 0.0
                            focusPolicy: Qt.NoFocus
                            Accessible.name: rowCard.isHidden ? qsTr("Restore host") : qsTr("Hide host")
                            ToolTip.visible: hovered
                            ToolTip.text: rowCard.isHidden ? qsTr("Restore host") : qsTr("Hide host")
                            onClicked: dlg.disc.setHostIgnored(modelData.ip, modelData.mac, !rowCard.isHidden)
                            background: Rectangle {
                                implicitWidth: theme.spacePx(26)
                                implicitHeight: theme.spacePx(26)
                                radius: Math.min(4, theme.radius)
                                color: parent.hovered ? dlg.hoverBg : "transparent"
                            }
                            contentItem: Item {
                                IconGlyph {
                                    anchors.centerIn: parent
                                    name: rowCard.isHidden ? "eye" : "eye-off"
                                    size: 13
                                    color: dlg.mutedColor
                                }
                            }
                        }
                    }
                }
            }

            // Empty state.
            ColumnLayout {
                anchors.centerIn: parent
                visible: dlg.filteredResults.length === 0
                spacing: 8
                width: Math.min(parent.width - 40, 360)

                IconGlyph {
                    Layout.alignment: Qt.AlignHCenter
                    name: "radar"
                    size: 26
                    color: dlg.mutedColor
                    opacity: 0.55
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    font.pixelSize: theme.fontPx(13)
                    font.bold: true
                    text: (dlg.disc && dlg.disc.scanning)
                        ? qsTr("Scanning your network…")
                        : ((dlg.disc && dlg.disc.scanCompleted)
                            ? (dlg.hasActiveFilter ? qsTr("No matches for this filter") : qsTr("Nothing new to add"))
                            : qsTr("Ready to scan"))
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    font.pixelSize: theme.fontPx(11.5)
                    color: dlg.mutedColor
                    text: (dlg.disc && dlg.disc.scanning)
                        ? qsTr("Devices exposing SSH, RDP, VNC, or Web services will appear here as they respond.")
                        : ((dlg.disc && dlg.disc.scanCompleted)
                            ? (dlg.hasActiveFilter
                                ? qsTr("Clear filters to see all discovered devices.")
                                : qsTr("All responding hosts are already saved or hidden."))
                            : qsTr("Pick a local subnet or enter a CIDR range (e.g. 192.168.10.0/24) and click Scan."))
                }
                Button {
                    visible: dlg.hasActiveFilter && !(dlg.disc && dlg.disc.scanning)
                    Layout.alignment: Qt.AlignHCenter
                    flat: true
                    text: qsTr("Clear filters")
                    font.pixelSize: theme.fontPx(11.5)
                    onClicked: dlg.resetFilters()
                }
            }
        }

        // Inline quick new-folder row (toggled from the footer picker).
        Rectangle {
            visible: dlg.creatingFolder && dlg.activeTab === "to_add"
            Layout.fillWidth: true
            Layout.leftMargin: theme.spacePx(20)
            Layout.rightMargin: theme.spacePx(20)
            Layout.bottomMargin: theme.spacePx(8)
            implicitHeight: newFldRow.implicitHeight + 12
            radius: Math.min(6, theme.radius)
            color: dlg.panelColor
            border.width: 1
            border.color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.40)
            RowLayout {
                id: newFldRow
                anchors.fill: parent
                anchors.leftMargin: 10; anchors.rightMargin: 8
                spacing: 8
                TextInput {
                    id: newFolderField
                    Layout.fillWidth: true
                    color: theme.foreground
                    font.pixelSize: theme.fontPx(12)
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    onAccepted: dlg.createInlineFolder()
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: newFolderField.text === ""
                        text: qsTr("Folder name")
                        font.pixelSize: theme.fontPx(11.5)
                        color: dlg.mutedColor
                    }
                }
                Button { flat: true; implicitHeight: 26; text: qsTr("Cancel"); font.pixelSize: theme.fontPx(11); onClicked: dlg.creatingFolder = false }
                Button {
                    implicitHeight: 26
                    implicitWidth: Math.max(64, cfLbl.implicitWidth + 16)
                    topInset: 0; bottomInset: 0; verticalPadding: 0; leftPadding: 8; rightPadding: 8
                    enabled: newFolderField.text.trim() !== ""
                    onClicked: dlg.createInlineFolder()
                    background: Rectangle { radius: Math.min(4, theme.radius); color: theme.accent; opacity: parent.enabled ? 1.0 : 0.4 }
                    contentItem: Label { id: cfLbl; text: qsTr("Create"); font.pixelSize: theme.fontPx(11); font.bold: true; color: theme.accentForeground; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                }
            }
        }

        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: dlg.dividerColor }

        // ── Calm single-step footer ─────────────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: theme.spacePx(20)
            Layout.rightMargin: theme.spacePx(20)
            Layout.topMargin: theme.spacePx(10)
            Layout.bottomMargin: theme.spacePx(12)
            spacing: theme.spacePx(8)

            // To-add folder selector (only when brand-new devices are involved).
            RowLayout {
                visible: dlg.activeTab === "to_add" && (dlg.selectedCount === 0 || dlg.selectedNewDeviceCount > 0)
                spacing: 6
                Label {
                    text: qsTr("Add to")
                    font.pixelSize: theme.fontPx(12)
                    color: dlg.mutedColor
                }
                ComboBox {
                    id: groupBox
                    Layout.preferredWidth: theme.spacePx(185)
                    Layout.preferredHeight: theme.spacePx(32)
                    model: dlg.groupOptions
                    textRole: "label"
                    valueRole: "path"
                    Material.roundedScale: theme.radius
                    onActivated: dlg.targetGroup = currentValue
                }
                Button {
                    flat: true
                    implicitWidth: theme.spacePx(28)
                    implicitHeight: theme.spacePx(28)
                    padding: 0; leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                    leftInset: 0; rightInset: 0; topInset: 0; bottomInset: 0
                    focusPolicy: Qt.NoFocus
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("New folder")
                    onClicked: {
                        dlg.creatingFolder = !dlg.creatingFolder
                        if (dlg.creatingFolder)
                            newFolderField.forceActiveFocus()
                    }
                    background: Rectangle {
                        implicitWidth: theme.spacePx(28)
                        implicitHeight: theme.spacePx(28)
                        radius: Math.min(4, theme.radius)
                        color: parent.hovered ? dlg.subtleBg : "transparent"
                    }
                    contentItem: Item {
                        IconGlyph { anchors.centerIn: parent; name: "folder-plus"; size: 13; color: dlg.creatingFolder ? theme.accent : dlg.mutedColor }
                    }
                }
            }

            Label {
                visible: dlg.activeTab === "to_add" && dlg.selectedCount > 0 && dlg.selectedNewDeviceCount === 0
                text: qsTr("Matches existing host groups")
                font.pixelSize: theme.fontPx(11.5)
                color: dlg.mutedColor
            }

            Button {
                visible: (dlg.activeTab === "to_add" || dlg.activeTab === "hidden") && dlg.filteredResults.length > 0
                flat: true
                implicitHeight: theme.spacePx(28)
                text: dlg.selectedCount > 0 ? qsTr("Clear") : qsTr("Select all")
                font.pixelSize: theme.fontPx(11.5)
                onClicked: dlg.selectedCount > 0 ? dlg.clearSelection() : dlg.selectAllVisible()
            }

            Item { Layout.fillWidth: true }

            Button {
                visible: dlg.activeTab !== "saved" && dlg.selectedCount > 0
                flat: true
                implicitHeight: theme.spacePx(32)
                text: dlg.activeTab === "hidden" ? qsTr("Restore (%1)").arg(dlg.selectedCount) : qsTr("Hide")
                font.pixelSize: theme.fontPx(12)
                onClicked: dlg.toggleIgnoreSelected(dlg.activeTab !== "hidden")
            }

            Button {
                id: importBtn
                objectName: "discoverImportButton"
                visible: dlg.activeTab === "to_add"
                readonly property int importCount: dlg.selectedImportableCount()
                enabled: importCount > 0 && !backend.activeWorkspaceReadOnly
                Layout.preferredHeight: theme.spacePx(32)
                implicitWidth: Math.max(theme.spacePx(96), importLbl.implicitWidth + 24)
                topInset: 0; bottomInset: 0; verticalPadding: 0; leftPadding: 12; rightPadding: 12
                onClicked: dlg.addSelected()
                background: Rectangle {
                    radius: Math.min(6, theme.radius)
                    color: theme.accent
                    opacity: importBtn.enabled ? (importBtn.down ? 0.85 : 1.0) : 0.42
                }
                contentItem: Label {
                    id: importLbl
                    text: importBtn.importCount > 0 ? qsTr("Add (%1)").arg(importBtn.importCount) : qsTr("Add")
                    font.pixelSize: theme.fontPx(12)
                    font.bold: true
                    color: theme.accentForeground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            Button {
                visible: dlg.activeTab !== "to_add"
                flat: true
                text: qsTr("Done")
                font.pixelSize: theme.fontPx(12)
                onClicked: dlg.close()
            }
        }
    }
}
