import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: inspectorPane
    objectName: "inspectorPane"
    required property var presentation
    readonly property bool menuOpen: hostMoreMenu.opened

    signal editHostRequested(var host)
    signal moveHostRequested(var host)
    signal deleteHostRequested(var host)
    signal editCredentialRequested(var credential)
    signal deleteCredentialRequested(var credential)

    function closeMenu() { hostMoreMenu.close() }
    color: presentation.panelColor

    StackLayout {
        anchors.fill: parent
        anchors.margins: presentation.compactInspector ? 12 : 20
        currentIndex: presentation.isCredView ? 1 : 0

        // Inspector 0: Host detail.
        Item {
            Label {
                anchors.centerIn: parent
                visible: !presentation.hasSelection
                text: qsTr("Select a host")
                color: presentation.mutedColor
            }

            Flickable {
                anchors.fill: parent
                visible: presentation.hasSelection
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

                        ProtocolBadge { protocol: presentation.selected.protocol || "ssh" }

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: theme.spacePx(24)
                            radius: Math.min(4, theme.radius)
                            color: inspGrpMouse.containsMouse ? presentation.hoverBg : "transparent"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 6
                                anchors.rightMargin: 6
                                spacing: 5
                                IconGlyph {
                                    name: "folder"
                                    size: 11
                                    color: presentation.selected.group ? theme.accent : presentation.mutedColor
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: presentation.selected.group || qsTr("Ungrouped")
                                    font.pixelSize: theme.fontPx(11)
                                    color: presentation.mutedColor
                                    elide: Text.ElideRight
                                }
                            }
                            MouseArea {
                                id: inspGrpMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: inspectorPane.moveHostRequested(presentation.selected)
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
                            onClicked: backend.toggleFavorite(presentation.selected.id)
                            contentItem: Item {
                                IconGlyph {
                                    anchors.centerIn: parent
                                    name: presentation.selected.favorite ? "star-filled" : "star"
                                    size: 15
                                    color: presentation.selected.favorite ? theme.accent : presentation.mutedColor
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
                            text: presentation.selected.name || ""
                            font.pixelSize: theme.fontPx(18)
                            font.bold: true
                            wrapMode: Text.Wrap
                        }
                        TextEdit {
                            Layout.fillWidth: true
                            readOnly: true
                            selectByMouse: true
                            activeFocusOnTab: false
                            text: presentation.selected.displayTarget || ""
                            font.family: theme.monoFont
                            font.pixelSize: theme.fontPx(12)
                            color: presentation.mutedColor
                            selectionColor: presentation.selectionColor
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
                        visible: presentation.hasSelection && backend.availableTools[presentation.selected.protocol || "ssh"] === false
                        Layout.fillWidth: true
                        implicitHeight: toolWarnCol.implicitHeight + 24
                        radius: Math.min(6, theme.radius)
                        color: Qt.rgba(presentation.warnColor.r, presentation.warnColor.g, presentation.warnColor.b, theme.light ? 0.08 : 0.12)
                        border.width: 1
                        border.color: Qt.rgba(presentation.warnColor.r, presentation.warnColor.g, presentation.warnColor.b, theme.light ? 0.28 : 0.36)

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
                                    color: presentation.warnColor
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
                                        text: presentation.missingClientTitle(presentation.selected.protocol || "")
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        wrapMode: Text.Wrap
                                        font.pixelSize: theme.fontPx(11)
                                        color: presentation.mutedColor
                                        text: presentation.missingClientDetail(presentation.selected.protocol || "")
                                    }
                                }
                            }

                            Button {
                                id: inspectorInstallBtn
                                objectName: "inspectorInstallButton"
                                visible: backend.installPackageForProtocol(presentation.selected.protocol || "") !== ""
                                Layout.fillWidth: true
                                implicitHeight: 32
                                topInset: 0
                                bottomInset: 0
                                verticalPadding: 0
                                leftPadding: 12
                                rightPadding: 12
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.installClientForProtocol(presentation.selected.protocol || "")
                                background: Rectangle {
                                    radius: Math.min(4, theme.radius)
                                    color: inspectorInstallBtn.down
                                        ? Qt.rgba(presentation.warnColor.r, presentation.warnColor.g, presentation.warnColor.b, theme.light ? 0.28 : 0.34)
                                        : (inspectorInstallBtn.hovered
                                           ? Qt.rgba(presentation.warnColor.r, presentation.warnColor.g, presentation.warnColor.b, theme.light ? 0.22 : 0.28)
                                           : Qt.rgba(presentation.warnColor.r, presentation.warnColor.g, presentation.warnColor.b, theme.light ? 0.16 : 0.20))
                                }
                                contentItem: RowLayout {
                                    spacing: 6
                                    Item { Layout.fillWidth: true }
                                    IconGlyph {
                                        name: "download"
                                        size: 13
                                        color: presentation.warnColor
                                        Layout.alignment: Qt.AlignVCenter
                                    }
                                    Label {
                                        text: qsTr("Install %1").arg(backend.installPackageForProtocol(presentation.selected.protocol || ""))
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
                            ToolTip.visible: presentation.compactInspector && hovered
                            ToolTip.text: qsTr("Edit")
                            onClicked: inspectorPane.editHostRequested(presentation.selected)
                            contentItem: RowLayout {
                                id: editRow
                                spacing: 4
                                Item { Layout.fillWidth: true }
                                IconGlyph { name: "edit"; size: 13; color: theme.foreground }
                                Label { visible: !presentation.compactInspector; text: qsTr("Edit"); font.pixelSize: theme.fontPx(12); color: theme.foreground }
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
                            ToolTip.visible: presentation.compactInspector && hovered
                            ToolTip.text: qsTr("Check")
                            onClicked: backend.probeSelected()
                            contentItem: RowLayout {
                                id: chkRow
                                spacing: 4
                                Item { Layout.fillWidth: true }
                                IconGlyph { name: "activity"; size: 13; color: theme.foreground }
                                Label { visible: !presentation.compactInspector; text: qsTr("Check"); font.pixelSize: theme.fontPx(12); color: theme.foreground }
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
                                x: presentation.rightToLeft ? 0 : (moreBtn.width - width)
                                y: moreBtn.height + 4
                                padding: 4
                                modal: true
                                focus: true
                                background: Rectangle {
                                    implicitWidth: 212
                                    color: theme.background
                                    border.color: presentation.borderColor
                                    border.width: 1
                                    radius: Math.min(6, theme.radius)
                                }
                                MenuItem {
                                    id: rdpAsMenuItem
                                    visible: presentation.selected.protocol === "rdp"
                                    implicitHeight: visible ? 36 : 0
                                    height: visible ? 36 : 0
                                    leftPadding: 10
                                    rightPadding: 10
                                    text: qsTr("Connect as…")
                                    onTriggered: backend.connectRdpPrompted(presentation.selected.id)
                                    contentItem: RowLayout {
                                        spacing: 8
                                        LayoutMirroring.enabled: presentation.rightToLeft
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
                                    onTriggered: inspectorPane.moveHostRequested(presentation.selected)
                                    contentItem: RowLayout {
                                        spacing: 8
                                        LayoutMirroring.enabled: presentation.rightToLeft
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
                                    onTriggered: backend.duplicateConnection(presentation.selected.id)
                                    contentItem: RowLayout {
                                        spacing: 8
                                        LayoutMirroring.enabled: presentation.rightToLeft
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
                                    onTriggered: inspectorPane.deleteHostRequested(presentation.selected)
                                    contentItem: RowLayout {
                                        spacing: 8
                                        LayoutMirroring.enabled: presentation.rightToLeft
                                        LayoutMirroring.childrenInherit: true
                                        IconGlyph { name: "trash"; size: 13; color: presentation.dangerColor }
                                        Label {
                                            Layout.fillWidth: true
                                            text: delMenuItem.text
                                            font.pixelSize: theme.fontPx(12)
                                            color: presentation.dangerColor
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
                        visible: !!presentation.selected.ignoreCert
                            || (presentation.selected.protocol === "web" && (presentation.selected.displayTarget || "").startsWith("http://"))
                        color: Qt.rgba(presentation.warnColor.r, presentation.warnColor.g, presentation.warnColor.b, 0.12)
                        border.width: 1
                        border.color: Qt.rgba(presentation.warnColor.r, presentation.warnColor.g, presentation.warnColor.b, 0.4)

                        RowLayout {
                            id: warnRow
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 8
                            IconGlyph { name: "alert"; size: 14; color: presentation.warnColor }
                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                font.pixelSize: theme.fontPx(11)
                                color: presentation.warnColor
                                text: presentation.selected.ignoreCert
                                    ? qsTr("Certificate verification is disabled.")
                                    : qsTr("Unencrypted HTTP connection.")
                            }
                        }
                    }

                    // Credential Resolution card (not applicable to Web browser launches).
                    Rectangle {
                        visible: (presentation.selected.protocol || "ssh") !== "web"
                        Layout.fillWidth: true
                        implicitHeight: credCard.implicitHeight + 20
                        radius: Math.min(6, theme.radius)
                        color: presentation.subtleBg
                        border.width: 1
                        border.color: presentation.borderColor

                        ColumnLayout {
                            id: credCard
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 6

                            readonly property var res: presentation.selected.resolvedCredential || {}

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                IconGlyph {
                                    name: credCard.res.sourceKind === "missing" ? "alert" : (credCard.res.hasKeyringPassword ? "lock" : "key")
                                    size: 13
                                    color: credCard.res.sourceKind === "missing" ? presentation.dangerColor : theme.accent
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("CREDENTIAL")
                                    font.pixelSize: theme.fontPx(10)
                                    font.bold: true
                                    font.letterSpacing: 0.8
                                    color: presentation.mutedColor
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
                                    color: presentation.dangerColor
                                    Accessible.role: Accessible.Button
                                    Accessible.name: qsTr("Fix")
                                    HoverHandler { id: fixCredHover }
                                    MouseArea {
                                        anchors.fill: parent
                                        anchors.margins: -6
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: inspectorPane.editHostRequested(presentation.selected)
                                    }
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                text: presentation.credSourceLabel(credCard.res)
                                font.pixelSize: theme.fontPx(12)
                                font.bold: true
                                wrapMode: Text.Wrap
                                color: credCard.res.sourceKind === "missing" ? presentation.dangerColor : theme.foreground
                            }

                            Label {
                                Layout.fillWidth: true
                                visible: !!(credCard.res.username || credCard.res.keyFile)
                                font.family: theme.monoFont
                                font.pixelSize: theme.fontPx(11)
                                color: presentation.mutedColor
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
                                visible: presentation.selected.protocol === "ssh" && !(credCard.res.username)
                                font.pixelSize: theme.fontPx(11)
                                color: presentation.warnColor
                                wrapMode: Text.Wrap
                                text: qsTr("No username configured — SSH will use your local login.")
                            }

                            Label {
                                Layout.fillWidth: true
                                visible: presentation.selected.protocol === "ssh" && !!credCard.res.hasKeyringPassword && !credCard.res.keyFile
                                font.pixelSize: theme.fontPx(11)
                                color: presentation.warnColor
                                wrapMode: Text.Wrap
                                text: qsTr("Saved keyring password is not auto-filled for SSH — SSH will prompt or use your agent.")
                            }

                            Label {
                                Layout.fillWidth: true
                                visible: !!(credCard.res.keyFile) && !!presentation.selected.keyFileMissing
                                font.pixelSize: theme.fontPx(11)
                                color: presentation.warnColor
                                wrapMode: Text.Wrap
                                text: qsTr("SSH key file not found on this machine: %1").arg(credCard.res.keyFile || "")
                            }

                            Label {
                                Layout.fillWidth: true
                                visible: presentation.selected.protocol === "ssh" && backend.activeWorkspaceLinked && !!(presentation.selected.extraArgs)
                                font.pixelSize: theme.fontPx(11)
                                color: presentation.warnColor
                                wrapMode: Text.Wrap
                                text: qsTr("Shared host uses custom SSH flags: %1").arg(presentation.selected.extraArgs || "")
                            }
                        }
                    }

                    // Connection details card.
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: metaGrid.implicitHeight + 22
                        radius: Math.min(6, theme.radius)
                        color: presentation.subtleBg
                        border.width: 1
                        border.color: presentation.borderColor

                        GridLayout {
                            id: metaGrid
                            anchors.fill: parent
                            anchors.margins: 12
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 8

                            Label { text: qsTr("Status"); font.pixelSize: theme.fontPx(11); color: presentation.mutedColor }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Rectangle {
                                    Layout.preferredWidth: 7
                                    Layout.preferredHeight: 7
                                    radius: 3.5
                                    color: presentation.probeColor(presentation.selected.probeState || "unknown")
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: presentation.probeLabel(presentation.selected)
                                    font.pixelSize: theme.fontPx(12)
                                    wrapMode: Text.Wrap
                                }
                            }

                            Label { visible: !!(presentation.selected.effectiveDeviceType); text: qsTr("Type"); font.pixelSize: theme.fontPx(11); color: presentation.mutedColor }
                            RowLayout {
                                visible: !!(presentation.selected.effectiveDeviceType)
                                Layout.fillWidth: true
                                spacing: 6
                                IconGlyph {
                                    name: presentation.deviceIcon(presentation.selected.effectiveDeviceType || "")
                                    size: 12
                                    color: presentation.mutedColor
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: presentation.deviceTypeLabel(presentation.selected)
                                    font.pixelSize: theme.fontPx(12)
                                    wrapMode: Text.Wrap
                                }
                            }

                            Label { text: qsTr("Host"); font.pixelSize: theme.fontPx(11); color: presentation.mutedColor }
                            Label { Layout.fillWidth: true; text: presentation.selected.host || ""; font.family: theme.monoFont; font.pixelSize: theme.fontPx(12); wrapMode: Text.WrapAnywhere }

                            Label { text: qsTr("Port"); font.pixelSize: theme.fontPx(11); color: presentation.mutedColor }
                            Label { text: String(presentation.selected.port || ""); font.family: theme.monoFont; font.pixelSize: theme.fontPx(12) }

                            Label { text: qsTr("Last used"); font.pixelSize: theme.fontPx(11); color: presentation.mutedColor }
                            Label { Layout.fillWidth: true; font.family: theme.monoFont; font.pixelSize: theme.fontPx(12); text: presentation.formatLastConnected(presentation.selected.lastConnected); wrapMode: Text.Wrap }

                            Label { visible: presentation.hostOptionsSummary(presentation.selected) !== ""; text: qsTr("Options"); font.pixelSize: theme.fontPx(11); color: presentation.mutedColor }
                            Label { visible: presentation.hostOptionsSummary(presentation.selected) !== ""; Layout.fillWidth: true; font.pixelSize: theme.fontPx(12); text: presentation.hostOptionsSummary(presentation.selected); wrapMode: Text.Wrap }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: !!(presentation.selected.notes)
                        spacing: 4
                        Label {
                            text: qsTr("NOTES")
                            font.pixelSize: theme.fontPx(10)
                            font.bold: true
                            font.letterSpacing: 0.8
                            color: presentation.mutedColor
                        }
                        Label {
                            Layout.fillWidth: true
                            text: presentation.selected.notes || ""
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
                visible: !presentation.hasCredSelection
                text: qsTr("Select a credential")
                color: presentation.mutedColor
            }

            Flickable {
                anchors.fill: parent
                visible: presentation.hasCredSelection
                contentHeight: credDetailCol.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds

                ColumnLayout {
                    id: credDetailCol
                    width: parent.width
                    spacing: 14

                    readonly property var usage: presentation.selectedCred.usage || {}

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        ProtocolBadge { protocol: presentation.selectedCred.kind || "password" }
                        Label {
                            visible: !!presentation.selectedCred.isWorkspaceDefault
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
                            text: presentation.selectedCred.name || ""
                            font.pixelSize: theme.fontPx(18)
                            font.bold: true
                            wrapMode: Text.Wrap
                        }
                        TextEdit {
                            Layout.fillWidth: true
                            readOnly: true
                            selectByMouse: true
                            activeFocusOnTab: false
                            text: presentation.selectedCred.summary || ""
                            font.family: theme.monoFont
                            font.pixelSize: theme.fontPx(12)
                            color: presentation.mutedColor
                            selectionColor: presentation.selectionColor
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
                        onClicked: inspectorPane.editCredentialRequested(presentation.selectedCred)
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
                            onClicked: backend.duplicateCredential(presentation.selectedCred.id)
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
                            onClicked: inspectorPane.deleteCredentialRequested(presentation.selectedCred)
                            contentItem: RowLayout {
                                spacing: 6
                                Item { Layout.fillWidth: true }
                                IconGlyph { name: "trash"; size: 13; color: presentation.dangerColor; Layout.alignment: Qt.AlignVCenter }
                                Label { text: qsTr("Delete"); font.pixelSize: theme.fontPx(12); color: presentation.dangerColor; verticalAlignment: Text.AlignVCenter; Layout.alignment: Qt.AlignVCenter }
                                Item { Layout.fillWidth: true }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: credMeta.implicitHeight + 22
                        radius: Math.min(6, theme.radius)
                        color: presentation.subtleBg
                        border.width: 1
                        border.color: presentation.borderColor

                        GridLayout {
                            id: credMeta
                            anchors.fill: parent
                            anchors.margins: 12
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 8

                            Label { visible: !!(presentation.selectedCred.username); text: qsTr("Username"); font.pixelSize: theme.fontPx(11); color: presentation.mutedColor }
                            Label { visible: !!(presentation.selectedCred.username); Layout.fillWidth: true; text: presentation.selectedCred.username || ""; font.family: theme.monoFont; font.pixelSize: theme.fontPx(12) }

                            Label { visible: !!(presentation.selectedCred.domain); text: qsTr("Domain"); font.pixelSize: theme.fontPx(11); color: presentation.mutedColor }
                            Label { visible: !!(presentation.selectedCred.domain); Layout.fillWidth: true; text: presentation.selectedCred.domain || ""; font.family: theme.monoFont; font.pixelSize: theme.fontPx(12) }

                            Label { visible: !!(presentation.selectedCred.keyFile); text: qsTr("SSH key"); font.pixelSize: theme.fontPx(11); color: presentation.mutedColor }
                            Label { visible: !!(presentation.selectedCred.keyFile); Layout.fillWidth: true; text: presentation.selectedCred.keyFile || ""; font.family: theme.monoFont; font.pixelSize: theme.fontPx(12); wrapMode: Text.WrapAnywhere }

                            Label { text: qsTr("Secret"); font.pixelSize: theme.fontPx(11); color: presentation.mutedColor }
                            Label {
                                Layout.fillWidth: true
                                font.pixelSize: theme.fontPx(12)
                                text: presentation.selectedCred.hasKeyringPassword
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
                            color: presentation.mutedColor
                        }

                        Label {
                            visible: (!credDetailCol.usage.hosts || credDetailCol.usage.hosts.length === 0)
                                && (!credDetailCol.usage.groups || credDetailCol.usage.groups.length === 0)
                                && !credDetailCol.usage.isWorkspaceDefault
                            text: qsTr("Not assigned to any host or group yet.")
                            font.pixelSize: theme.fontPx(12)
                            color: presentation.mutedColor
                            wrapMode: Text.Wrap
                        }

                        Repeater {
                            model: credDetailCol.usage.groups || []
                            delegate: Rectangle {
                                required property string modelData
                                Layout.fillWidth: true
                                implicitHeight: theme.spacePx(30)
                                radius: Math.min(4, theme.radius)
                                color: usedGrpHover.hovered ? presentation.hoverBg : presentation.subtleBg
                                border.width: 1
                                border.color: usedGrpHover.hovered ? presentation.borderColor : "transparent"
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
                                color: usedHostHover.hovered ? presentation.hoverBg : presentation.subtleBg
                                border.width: 1
                                border.color: usedHostHover.hovered ? presentation.borderColor : "transparent"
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
                        visible: !!(presentation.selectedCred.notes)
                        spacing: 4
                        Label {
                            text: qsTr("NOTES")
                            font.pixelSize: theme.fontPx(10)
                            font.bold: true
                            font.letterSpacing: 0.8
                            color: presentation.mutedColor
                        }
                        Label {
                            Layout.fillWidth: true
                            text: presentation.selectedCred.notes || ""
                            font.pixelSize: theme.fontPx(12)
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }
        }
    }
}
