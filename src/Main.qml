import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1120
    height: 700
    minimumWidth: 760
    minimumHeight: 480
    visible: true
    title: "Reach"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color panelColor: theme.colors.lighter_background || theme.background
    readonly property color sidebarColor: theme.colors.dark_background || theme.background
    readonly property color borderColor: theme.colors.selection || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.16)
    readonly property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.68 : 0.66)
    readonly property color dangerColor: theme.colors.red || "#e0265c"
    readonly property color okColor: theme.colors.green || "#587539"
    readonly property color warnColor: theme.colors.orange || "#b15c00"

    readonly property bool typing: searchField.activeFocus || connectionDialog.opened || deleteDialog.opened
    readonly property var selected: backend.selectedConnection
    readonly property bool hasSelection: !!selected && !!selected.id

    function formatLastConnected(iso) {
        // Read translator.language so changing the desktop language updates dates live.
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
        return Qt.rgba(win.mutedColor.r, win.mutedColor.g, win.mutedColor.b, 0.45)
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

    function activeViewTitle() {
        if (backend.groupFilter === "__favorites__") return qsTr("Favorites")
        if (backend.groupFilter === "__recent__") return qsTr("Recent")
        if (backend.groupFilter === "__all__") return qsTr("All connections")
        return backend.groupFilter
    }

    // Shortcuts: single-key bindings pause while typing in a field or dialog.
    Shortcut { sequence: "?"; enabled: !win.typing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "F1"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "N"; enabled: !win.typing; onActivated: connectionDialog.openNew(backend.groupFilter) }
    Shortcut { sequence: "Ctrl+N"; onActivated: connectionDialog.openNew(backend.groupFilter) }
    Shortcut { sequence: "E"; enabled: !win.typing && win.hasSelection; onActivated: connectionDialog.openEdit(win.selected) }
    Shortcut { sequence: "Ctrl+E"; enabled: win.hasSelection; onActivated: connectionDialog.openEdit(win.selected) }
    Shortcut { sequence: "I"; enabled: !win.typing; onActivated: backend.openImportPicker() }
    Shortcut { sequence: "Ctrl+I"; onActivated: backend.openImportPicker() }
    Shortcut { sequence: "/"; enabled: !win.typing; onActivated: searchField.forceActiveFocus() }
    Shortcut { sequence: "Ctrl+F"; onActivated: searchField.forceActiveFocus() }
    Shortcut { sequence: "Up"; enabled: !win.typing; onActivated: backend.selectRelative(-1) }
    Shortcut { sequence: "Down"; enabled: !win.typing; onActivated: backend.selectRelative(1) }
    Shortcut { sequence: "K"; enabled: !win.typing; onActivated: backend.selectRelative(-1) }
    Shortcut { sequence: "J"; enabled: !win.typing; onActivated: backend.selectRelative(1) }
    Shortcut { sequence: "Return"; enabled: !win.typing && win.hasSelection; onActivated: backend.connectSelected() }
    Shortcut { sequence: "Space"; enabled: !win.typing && win.hasSelection; onActivated: backend.connectSelected() }
    Shortcut { sequence: "P"; enabled: !win.typing && win.hasSelection; onActivated: backend.probeSelected() }
    Shortcut { sequence: "Shift+P"; enabled: !win.typing && backend.filteredCount > 0; onActivated: backend.probeVisible() }
    Shortcut { sequence: "F"; enabled: !win.typing && win.hasSelection; onActivated: backend.toggleFavorite(win.selected.id) }
    Shortcut { sequence: "C"; enabled: !win.typing && win.hasSelection; onActivated: backend.copyTarget(win.selected.id) }
    Shortcut { sequence: "D"; enabled: !win.typing && win.hasSelection; onActivated: backend.duplicateConnection(win.selected.id) }
    Shortcut { sequence: "Delete"; enabled: !win.typing && win.hasSelection; onActivated: deleteDialog.openFor(win.selected) }
    Shortcut { sequences: [StandardKey.Undo]; enabled: !searchField.activeFocus; onActivated: backend.undo() }
    Shortcut { sequences: [StandardKey.Redo]; enabled: !searchField.activeFocus; onActivated: backend.redo() }
    Shortcut { sequence: "1"; enabled: !win.typing; onActivated: backend.setProtocolFilter("all") }
    Shortcut { sequence: "2"; enabled: !win.typing; onActivated: backend.setProtocolFilter("ssh") }
    Shortcut { sequence: "3"; enabled: !win.typing; onActivated: backend.setProtocolFilter("rdp") }
    Shortcut { sequence: "4"; enabled: !win.typing; onActivated: backend.setProtocolFilter("vnc") }
    Shortcut { sequence: "5"; enabled: !win.typing; onActivated: backend.setProtocolFilter("web") }
    Shortcut { sequence: "6"; enabled: !win.typing; onActivated: backend.setProtocolFilter("vmware") }
    Shortcut {
        sequence: "Escape"
        onActivated: {
            if (help.opened) {
                help.close()
            } else if (searchField.activeFocus) {
                if (searchField.text !== "")
                    searchField.text = ""
                searchField.focus = false
            } else if (backend.searchQuery !== "") {
                backend.setSearchQuery("")
            }
        }
    }

    Item {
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

                // Left navigation rail: smart views and folder groups.
                Rectangle {
                    Layout.preferredWidth: 224
                    Layout.fillHeight: true
                    color: win.sidebarColor

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 10

                        // App wordmark header.
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.leftMargin: 4
                            Layout.rightMargin: 4
                            spacing: 10

                            Image {
                                Layout.preferredWidth: 22
                                Layout.preferredHeight: 22
                                source: "qrc:/reach.svg"
                                sourceSize.width: 44
                                sourceSize.height: 44
                                fillMode: Image.PreserveAspectFit
                            }

                            Label {
                                text: "Reach"
                                font.pixelSize: 16
                                font.bold: true
                                Layout.fillWidth: true
                            }

                            Label {
                                text: {
                                    const _lang = translator.language
                                    return backend.totalCount.toLocaleString(Qt.locale(), 'f', 0)
                                }
                                font.pixelSize: 11
                                color: win.mutedColor
                            }
                        }

                        // Primary sections.
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Repeater {
                                model: [
                                    { key: "__all__", label: qsTr("All connections"), count: backend.totalCount },
                                    { key: "__favorites__", label: qsTr("Favorites"), count: backend.favoriteCount },
                                    { key: "__recent__", label: qsTr("Recent"), count: backend.recentCount }
                                ]
                                delegate: Rectangle {
                                    required property var modelData
                                    readonly property bool active: backend.groupFilter === modelData.key
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 34
                                    radius: Math.min(4, theme.radius)
                                    color: active ? theme.colors.selection : "transparent"

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 10
                                        anchors.rightMargin: 10
                                        spacing: 8

                                        Label {
                                            Layout.fillWidth: true
                                            text: modelData.label
                                            font.pixelSize: 13
                                            font.bold: active
                                            elide: Text.ElideRight
                                        }
                                        Label {
                                            text: {
                                                const _lang = translator.language
                                                return modelData.count.toLocaleString(Qt.locale(), 'f', 0)
                                            }
                                            font.pixelSize: 11
                                            color: active ? theme.foreground : win.mutedColor
                                        }
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: backend.setGroupFilter(modelData.key)
                                    }
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 1
                            color: Qt.rgba(win.borderColor.r, win.borderColor.g, win.borderColor.b, 0.7)
                        }

                        Label {
                            Layout.leftMargin: 10
                            text: qsTr("GROUPS")
                            font.pixelSize: 10
                            font.bold: true
                            font.letterSpacing: 0.9
                            color: win.mutedColor
                        }

                        ListView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            spacing: 2
                            model: backend.groups
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                            delegate: Rectangle {
                                required property var modelData
                                readonly property bool active: backend.groupFilter === modelData.name
                                width: ListView.view.width
                                height: 32
                                radius: Math.min(4, theme.radius)
                                color: active ? theme.colors.selection : "transparent"

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    spacing: 6

                                    Label {
                                        Layout.fillWidth: true
                                        text: modelData.name
                                        font.pixelSize: 12
                                        font.bold: active
                                        elide: Text.ElideRight
                                    }
                                    Label {
                                        text: {
                                            const _lang = translator.language
                                            return modelData.count.toLocaleString(Qt.locale(), 'f', 0)
                                        }
                                        font.pixelSize: 11
                                        color: active ? theme.foreground : win.mutedColor
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: backend.setGroupFilter(modelData.name)
                                }
                            }

                            Label {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.top: parent.top
                                anchors.topMargin: 16
                                visible: backend.groups.length === 0
                                text: qsTr("No groups yet")
                                font.pixelSize: 12
                                color: win.mutedColor
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 1
                            color: Qt.rgba(win.borderColor.r, win.borderColor.g, win.borderColor.b, 0.7)
                        }

                        // Compact bottom actions.
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 4

                            Button {
                                objectName: "newButton"
                                Layout.fillWidth: true
                                text: qsTr("New")
                                flat: true
                                font.pixelSize: 12
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: connectionDialog.openNew(backend.groupFilter)
                            }
                            Button {
                                Layout.fillWidth: true
                                text: qsTr("Import")
                                flat: true
                                font.pixelSize: 12
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.openImportPicker()
                            }
                            Button {
                                Layout.preferredWidth: 36
                                text: "?"
                                flat: true
                                font.pixelSize: 12
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: help.opened ? help.close() : help.open()
                            }
                        }
                    }
                }

                // Hairline divider.
                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    color: win.borderColor
                }

                // Center connection list pane.
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: 320
                    color: theme.background

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 16
                        spacing: 12

                        // Search bar.
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            TextField {
                                id: searchField
                                objectName: "searchField"
                                Layout.fillWidth: true
                                Layout.preferredHeight: 40
                                font.pixelSize: 13
                                topPadding: 8
                                bottomPadding: 8
                                placeholderText: qsTr("Search hosts, users, or groups (/)")
                                text: backend.searchQuery
                                onTextChanged: backend.setSearchQuery(text)
                                onAccepted: {
                                    searchField.focus = false
                                    if (win.hasSelection)
                                        backend.connectSelected()
                                }
                            }

                            Button {
                                text: qsTr("Clear")
                                visible: backend.searchQuery !== ""
                                flat: true
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.setSearchQuery("")
                            }
                        }

                        // Protocol filter chips.
                        Flow {
                            Layout.fillWidth: true
                            spacing: 6

                            Repeater {
                                model: [
                                    { key: "all", label: qsTr("All") },
                                    { key: "ssh", label: "SSH" },
                                    { key: "rdp", label: "RDP" },
                                    { key: "vnc", label: "VNC" },
                                    { key: "web", label: "Web" },
                                    { key: "vmware", label: "VMware" }
                                ]
                                delegate: Rectangle {
                                    required property var modelData
                                    readonly property bool active: backend.protocolFilter === modelData.key
                                    implicitWidth: chipLabel.implicitWidth + 20
                                    implicitHeight: 26
                                    radius: Math.min(4, theme.radius)
                                    color: active ? theme.accent : win.panelColor
                                    border.width: active ? 0 : 1
                                    border.color: win.borderColor

                                    Label {
                                        id: chipLabel
                                        anchors.centerIn: parent
                                        text: modelData.label
                                        font.pixelSize: 11
                                        font.bold: active
                                        color: active ? theme.accentForeground : theme.foreground
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: backend.setProtocolFilter(modelData.key)
                                    }
                                }
                            }
                        }

                        // List header and toolbar.
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                Layout.fillWidth: true
                                text: win.activeViewTitle()
                                font.pixelSize: 15
                                font.bold: true
                                elide: Text.ElideRight
                            }

                            Label {
                                text: qsTr("%Ln hosts", "", backend.filteredCount)
                                font.pixelSize: 11
                                color: win.mutedColor
                            }

                            Button {
                                text: backend.probing ? qsTr("Checking…") : qsTr("Check")
                                flat: true
                                font.pixelSize: 11
                                enabled: backend.filteredCount > 0 && !backend.probing
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.probeVisible()
                            }

                            ComboBox {
                                Layout.preferredWidth: 112
                                Layout.preferredHeight: 34
                                font.pixelSize: 12
                                topPadding: 4
                                bottomPadding: 4
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                textRole: "text"
                                valueRole: "value"
                                model: [
                                    { text: qsTr("Name"), value: "name" },
                                    { text: qsTr("Recent"), value: "recent" },
                                    { text: qsTr("Protocol"), value: "protocol" },
                                    { text: qsTr("Group"), value: "group" }
                                ]
                                onActivated: backend.setSortMode(currentValue)
                            }
                        }

                        // Connections list.
                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            ListView {
                                id: listView
                                objectName: "connectionsList"
                                anchors.fill: parent
                                clip: true
                                spacing: 4
                                model: backend.connections
                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                                delegate: Rectangle {
                                    required property var modelData
                                    readonly property bool selectedRow: modelData.id === backend.selectedId
                                    width: ListView.view.width
                                    height: 58
                                    radius: Math.min(4, theme.radius)
                                    color: selectedRow
                                        ? theme.colors.selection
                                        : (rowMouse.containsMouse ? win.panelColor : "transparent")
                                    border.width: selectedRow ? 1 : 0
                                    border.color: selectedRow ? theme.accent : "transparent"

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 12
                                        spacing: 12

                                        // Reachability indicator dot.
                                        Rectangle {
                                            Layout.preferredWidth: 8
                                            Layout.preferredHeight: 8
                                            radius: 4
                                            color: win.probeColor(modelData.probeState)
                                        }

                                        ProtocolBadge {
                                            protocol: modelData.protocol
                                            compact: true
                                        }

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 2

                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 6

                                                Label {
                                                    Layout.fillWidth: true
                                                    text: modelData.name
                                                    font.pixelSize: 13
                                                    font.bold: true
                                                    elide: Text.ElideRight
                                                }
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                text: modelData.displayTarget
                                                font.pixelSize: 11
                                                color: win.mutedColor
                                                elide: Text.ElideRight
                                            }
                                        }

                                        Label {
                                            visible: modelData.probeState === "online" && modelData.latencyMs >= 0
                                            text: {
                                                const _lang = translator.language
                                                return qsTr("%1 ms").arg(modelData.latencyMs.toLocaleString(Qt.locale(), 'f', 0))
                                            }
                                            font.pixelSize: 11
                                            color: win.okColor
                                        }

                                        Label {
                                            text: modelData.favorite ? "★" : "☆"
                                            font.pixelSize: 14
                                            color: modelData.favorite ? theme.accent : Qt.rgba(win.mutedColor.r, win.mutedColor.g, win.mutedColor.b, 0.5)

                                            MouseArea {
                                                anchors.fill: parent
                                                anchors.margins: -6
                                                onClicked: backend.toggleFavorite(modelData.id)
                                            }
                                        }
                                    }

                                    MouseArea {
                                        id: rowMouse
                                        anchors.fill: parent
                                        anchors.rightMargin: 28
                                        hoverEnabled: true
                                        onClicked: backend.setSelectedId(modelData.id)
                                        onDoubleClicked: backend.connectById(modelData.id)
                                    }
                                }
                            }

                            // Empty state.
                            ColumnLayout {
                                anchors.centerIn: parent
                                visible: backend.filteredCount === 0
                                spacing: 12
                                width: Math.min(360, parent.width - 32)

                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: backend.totalCount === 0
                                        ? qsTr("No connections yet")
                                        : qsTr("No matching connections")
                                    font.pixelSize: 16
                                    font.bold: true
                                }

                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    wrapMode: Text.Wrap
                                    color: win.mutedColor
                                    font.pixelSize: 12
                                    text: backend.totalCount === 0
                                        ? qsTr("Add a host manually or import a Royal TS .rtsz XML file (secrets are skipped automatically).")
                                        : qsTr("Try clearing your search or protocol filter.")
                                }

                                RowLayout {
                                    Layout.alignment: Qt.AlignHCenter
                                    spacing: 8

                                    Button {
                                        id: emptyNewBtn
                                        visible: backend.totalCount === 0
                                        text: qsTr("New connection")
                                        highlighted: true
                                        Material.roundedScale: theme.radius
                                        focusPolicy: Qt.NoFocus
                                        onClicked: connectionDialog.openNew(backend.groupFilter)
                                        contentItem: Label {
                                            text: emptyNewBtn.text
                                            font: emptyNewBtn.font
                                            color: theme.accentForeground
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                        }
                                    }

                                    Button {
                                        visible: backend.totalCount === 0
                                        text: qsTr("Import .rtsz")
                                        Material.roundedScale: theme.radius
                                        focusPolicy: Qt.NoFocus
                                        onClicked: backend.openImportPicker()
                                    }

                                    Button {
                                        visible: backend.totalCount > 0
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

                // Hairline divider.
                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    color: win.borderColor
                }

                // Right detail inspector pane.
                Rectangle {
                    Layout.preferredWidth: 320
                    Layout.fillHeight: true
                    color: win.panelColor

                    Item {
                        anchors.fill: parent
                        anchors.margins: 20

                        Label {
                            anchors.centerIn: parent
                            visible: !win.hasSelection
                            text: qsTr("Select a connection")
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

                                    ProtocolBadge {
                                        protocol: win.selected.protocol || "ssh"
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: win.selected.group || qsTr("Ungrouped")
                                        font.pixelSize: 11
                                        color: win.mutedColor
                                        elide: Text.ElideRight
                                    }

                                    Button {
                                        text: win.selected.favorite ? "★" : "☆"
                                        flat: true
                                        Layout.preferredWidth: 34
                                        Material.roundedScale: theme.radius
                                        focusPolicy: Qt.NoFocus
                                        onClicked: backend.toggleFavorite(win.selected.id)
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 4

                                    Label {
                                        objectName: "detailName"
                                        Layout.fillWidth: true
                                        text: win.selected.name || ""
                                        font.pixelSize: 22
                                        font.bold: true
                                        wrapMode: Text.Wrap
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: win.selected.displayTarget || ""
                                        font.pixelSize: 12
                                        color: win.mutedColor
                                        wrapMode: Text.WrapAnywhere
                                    }
                                }

                                Button {
                                    id: connectBtn
                                    objectName: "connectButton"
                                    Layout.fillWidth: true
                                    text: qsTr("Connect")
                                    highlighted: true
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.NoFocus
                                    onClicked: backend.connectSelected()
                                    contentItem: Label {
                                        text: connectBtn.text
                                        font.pixelSize: 13
                                        font.bold: true
                                        color: theme.accentForeground
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                }

                                // Quick actions.
                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 4

                                    Button {
                                        text: qsTr("Edit")
                                        flat: true
                                        implicitHeight: 30
                                        leftPadding: 10
                                        rightPadding: 10
                                        font.pixelSize: 12
                                        Material.roundedScale: theme.radius
                                        focusPolicy: Qt.NoFocus
                                        onClicked: connectionDialog.openEdit(win.selected)
                                    }
                                    Button {
                                        text: qsTr("Check")
                                        flat: true
                                        implicitHeight: 30
                                        leftPadding: 10
                                        rightPadding: 10
                                        font.pixelSize: 12
                                        Material.roundedScale: theme.radius
                                        focusPolicy: Qt.NoFocus
                                        onClicked: backend.probeSelected()
                                    }
                                    Button {
                                        text: qsTr("Copy")
                                        flat: true
                                        implicitHeight: 30
                                        leftPadding: 10
                                        rightPadding: 10
                                        font.pixelSize: 12
                                        Material.roundedScale: theme.radius
                                        focusPolicy: Qt.NoFocus
                                        onClicked: backend.copyTarget(win.selected.id)
                                    }
                                    Button {
                                        text: qsTr("Duplicate")
                                        flat: true
                                        implicitHeight: 30
                                        leftPadding: 10
                                        rightPadding: 10
                                        font.pixelSize: 12
                                        Material.roundedScale: theme.radius
                                        focusPolicy: Qt.NoFocus
                                        onClicked: backend.duplicateConnection(win.selected.id)
                                    }
                                    Button {
                                        text: qsTr("Delete")
                                        flat: true
                                        implicitHeight: 30
                                        leftPadding: 10
                                        rightPadding: 10
                                        font.pixelSize: 12
                                        Material.roundedScale: theme.radius
                                        focusPolicy: Qt.NoFocus
                                        onClicked: deleteDialog.openFor(win.selected)
                                    }
                                }

                                // Security warning banners.
                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: warnLabel.implicitHeight + 16
                                    radius: Math.min(4, theme.radius)
                                    visible: !!win.selected.ignoreCert
                                        || (win.selected.protocol === "web" && (win.selected.displayTarget || "").startsWith("http://"))
                                    color: Qt.rgba(win.warnColor.r, win.warnColor.g, win.warnColor.b, 0.14)
                                    border.width: 1
                                    border.color: Qt.rgba(win.warnColor.r, win.warnColor.g, win.warnColor.b, 0.45)

                                    Label {
                                        id: warnLabel
                                        anchors.fill: parent
                                        anchors.margins: 8
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 11
                                        color: win.warnColor
                                        text: win.selected.ignoreCert
                                            ? qsTr("Certificate verification is disabled for this host.")
                                            : qsTr("Unencrypted HTTP connection.")
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 1
                                    color: Qt.rgba(win.borderColor.r, win.borderColor.g, win.borderColor.b, 0.7)
                                }

                                // Details grid.
                                GridLayout {
                                    Layout.fillWidth: true
                                    columns: 2
                                    columnSpacing: 12
                                    rowSpacing: 8

                                    Label { text: qsTr("Status"); font.pixelSize: 11; color: win.mutedColor }
                                    RowLayout {
                                        spacing: 6
                                        Rectangle {
                                            Layout.preferredWidth: 8
                                            Layout.preferredHeight: 8
                                            radius: 4
                                            color: win.probeColor(win.selected.probeState || "unknown")
                                        }
                                        Label {
                                            text: win.probeLabel(win.selected)
                                            font.pixelSize: 12
                                        }
                                    }

                                    Label { text: qsTr("Host"); font.pixelSize: 11; color: win.mutedColor }
                                    Label {
                                        Layout.fillWidth: true
                                        text: win.selected.host || ""
                                        font.pixelSize: 12
                                        wrapMode: Text.WrapAnywhere
                                    }

                                    Label { text: qsTr("Port"); font.pixelSize: 11; color: win.mutedColor }
                                    Label {
                                        text: String(win.selected.port || "")
                                        font.pixelSize: 12
                                    }

                                    Label {
                                        visible: !!(win.selected.username)
                                        text: qsTr("Username")
                                        font.pixelSize: 11
                                        color: win.mutedColor
                                    }
                                    Label {
                                        visible: !!(win.selected.username)
                                        Layout.fillWidth: true
                                        text: win.selected.username || ""
                                        font.pixelSize: 12
                                        elide: Text.ElideRight
                                    }

                                    Label {
                                        visible: !!(win.selected.domain)
                                        text: qsTr("Domain")
                                        font.pixelSize: 11
                                        color: win.mutedColor
                                    }
                                    Label {
                                        visible: !!(win.selected.domain)
                                        Layout.fillWidth: true
                                        text: win.selected.domain || ""
                                        font.pixelSize: 12
                                        elide: Text.ElideRight
                                    }

                                    Label { text: qsTr("Auth"); font.pixelSize: 11; color: win.mutedColor }
                                    Label {
                                        Layout.fillWidth: true
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                        text: win.selected.hasKeyringPassword
                                            ? qsTr("System keyring")
                                            : (win.selected.keyFile ? qsTr("SSH key") : qsTr("Prompt on connect"))
                                    }

                                    Label { text: qsTr("Last used"); font.pixelSize: 11; color: win.mutedColor }
                                    Label {
                                        Layout.fillWidth: true
                                        font.pixelSize: 12
                                        text: win.formatLastConnected(win.selected.lastConnected)
                                        wrapMode: Text.Wrap
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 1
                                    visible: !!(win.selected.notes)
                                    color: Qt.rgba(win.borderColor.r, win.borderColor.g, win.borderColor.b, 0.7)
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    visible: !!(win.selected.notes)
                                    spacing: 4

                                    Label {
                                        text: qsTr("Notes")
                                        font.pixelSize: 11
                                        color: win.mutedColor
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: win.selected.notes || ""
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                    }
                                }

                                Item { Layout.fillHeight: true }
                            }
                        }
                    }
                }
            }

            // Bottom status bar.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 30
                color: win.sidebarColor

                Rectangle {
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 1
                    color: win.borderColor
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 12

                    Label {
                        objectName: "statusLabel"
                        Layout.fillWidth: true
                        text: backend.statusMessage
                        font.pixelSize: 11
                        color: backend.statusIsError ? win.dangerColor : win.mutedColor
                        elide: Text.ElideRight
                    }

                    Label {
                        text: qsTr("? Shortcuts · / Search · N New · Return Connect")
                        font.pixelSize: 11
                        color: win.mutedColor
                    }
                }
            }
        }
    }

    ConnectionDialog {
        id: connectionDialog
    }

    Dialog {
        id: deleteDialog
        objectName: "deleteDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
            border.width: 1
            radius: theme.radius
        }
        title: qsTr("Delete connection")

        property string targetId: ""
        property string targetName: ""

        function openFor(conn) {
            targetId = conn.id || ""
            targetName = conn.name || ""
            open()
        }

        contentItem: Item {
            implicitWidth: 340
            implicitHeight: deleteMsg.implicitHeight
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                id: deleteMsg
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("Remove \"%1\" from Reach? You can undo with Ctrl+Z.").arg(deleteDialog.targetName)
            }
        }

        footer: RowLayout {
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("Cancel")
                flat: true
                Material.roundedScale: theme.radius
                onClicked: deleteDialog.close()
            }
            Button {
                id: confirmDeleteBtn
                text: qsTr("Delete")
                highlighted: true
                Material.roundedScale: theme.radius
                onClicked: {
                    backend.deleteConnection(deleteDialog.targetId)
                    deleteDialog.close()
                }
                contentItem: Label {
                    text: confirmDeleteBtn.text
                    font: confirmDeleteBtn.font
                    color: theme.accentForeground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }

    ShortcutOverlay {
        id: help
    }
}
