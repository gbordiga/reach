pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import qs.Commons
import qs.Commons as Commons
import qs.Ui
import "Model.js" as Model

Panel {
  id: root
  moduleName: "io.github.gbordiga.uplink-panel"
  ipcTarget: "io.github.gbordiga.uplink-panel"
  manageIpc: false

  readonly property var loadedPanel: panel.loadedContent
  readonly property var panelFlick: loadedPanel ? loadedPanel.panelFlick : null
  readonly property var rowsColumn: loadedPanel ? loadedPanel.rowsColumn : null

  // Look-tool overrides: `omarchy agent look plugin ... --set preview=true`
  property bool preview: false

  property string workspaceFilter: "__all__"
  property string searchQuery: ""
  property string connectError: ""
  property bool cursorActive: false
  property int hostIndex: 0

  readonly property var previewData: [
    {
      id: "11111111-1111-1111-1111-111111111111",
      name: "prod-app-01",
      protocol: "ssh",
      host: "10.10.20.11",
      port: 22,
      group: "Cloud / Production",
      displayTarget: "deploy@10.10.20.11",
      workspaceId: "ws-prod",
      workspaceSlug: "production",
      workspaceName: "Production",
      workspaceColor: "blue"
    },
    {
      id: "22222222-2222-2222-2222-222222222222",
      name: "win-erp-01",
      protocol: "rdp",
      host: "erp.internal.example",
      port: 3389,
      group: "Office / Servers",
      displayTarget: "CORP\\admin@erp.internal.example",
      workspaceId: "ws-prod",
      workspaceSlug: "production",
      workspaceName: "Production",
      workspaceColor: "blue"
    },
    {
      id: "33333333-3333-3333-3333-333333333333",
      name: "Proxmox Cluster",
      protocol: "web",
      host: "pve.lab.example",
      port: 8006,
      group: "Hypervisors",
      displayTarget: "https://pve.lab.example:8006",
      workspaceId: "ws-lab",
      workspaceSlug: "homelab",
      workspaceName: "Homelab",
      workspaceColor: "green"
    },
    {
      id: "44444444-4444-4444-4444-444444444444",
      name: "rack-kvm-01",
      protocol: "vnc",
      host: "192.168.10.15",
      port: 5900,
      group: "Hypervisors",
      displayTarget: "192.168.10.15",
      workspaceId: "ws-lab",
      workspaceSlug: "homelab",
      workspaceName: "Homelab",
      workspaceColor: "green"
    }
  ]

  readonly property var previewProbes: ({
    '["ws-prod","11111111-1111-1111-1111-111111111111"]': { state: "online", latencyMs: 12, reason: "" },
    '["ws-prod","22222222-2222-2222-2222-222222222222"]': { state: "offline", latencyMs: -1, reason: "Timed out reaching erp.internal.example:3389" },
    '["ws-lab","33333333-3333-3333-3333-333333333333"]': { state: "online", latencyMs: 4, reason: "" },
    '["ws-lab","44444444-4444-4444-4444-444444444444"]': { state: "online", latencyMs: 9, reason: "" }
  })

  readonly property var allFavorites: preview ? previewData : uplinkSvc.favorites
  readonly property var activeProbes: preview ? previewProbes : uplinkSvc.probeStates
  readonly property var workspaces: Model.collectWorkspaces(allFavorites)
  readonly property var filteredFavorites: Model.filterFavorites(allFavorites, workspaceFilter, searchQuery)
  readonly property var groupedRows: Model.buildRows(filteredFavorites)
  readonly property bool showWorkspaceChips: workspaces.length > 1

  readonly property int onlineCount: {
    var n = 0
    for (var i = 0; i < allFavorites.length; i++) {
      var p = probeFor(allFavorites[i])
      if (p.state === "online") n += 1
    }
    return n
  }

  readonly property int offlineCount: {
    var n = 0
    for (var i = 0; i < allFavorites.length; i++) {
      var p = probeFor(allFavorites[i])
      if (p.state === "offline") n += 1
    }
    return n
  }

  readonly property var barHost: bar
  readonly property var styleFont: Style.font
  readonly property var styleSpacing: Style.spacing
  readonly property color foreground: barHost ? barHost.foreground : Commons.Color.foreground
  readonly property color urgent: barHost ? barHost.urgent : Commons.Color.urgent
  readonly property color dim: Qt.darker(foreground, 1.55)
  readonly property color barIconColor: barForeground
  readonly property string fontFamily: barHost ? barHost.fontFamily : styleFont.family

  Commons.Translations {
    id: strings
    directory: Qt.resolvedUrl("i18n")
  }

  readonly property string errorText: {
    if (connectError !== "") return connectError
    if (preview || uplinkSvc.lastError === "") return ""
    if (uplinkSvc.lastError === "uplink_missing") return Model.plainText(strings.t("error.missing"), 180)
    if (uplinkSvc.lastError === "parse_error") return Model.plainText(strings.t("error.parse"), 180)
    if (uplinkSvc.lastError === "timeout") return Model.plainText(strings.t("error.timeout"), 180)
    return Model.plainText(uplinkSvc.lastError, 180)
  }

  readonly property string tooltipText: {
    if (!preview && !uplinkSvc.ready) return Model.plainText(strings.t("title"), 64)
    if (allFavorites.length === 0)
      return Model.tooltip(0, 0, strings.t("title"), strings.t("tooltip.empty"), "")
    return Model.plainText(
      strings.tn("tooltip.summary", allFavorites.length)
        .arg(Commons.I18n.formatNumber(allFavorites.length))
        .arg(Commons.I18n.formatNumber(workspaces.length)),
      160
    )
  }

  readonly property string heroMeta: {
    if (!preview && uplinkSvc.refreshing && !uplinkSvc.ready) return Model.plainText(strings.t("meta.loading"), 120)
    if (errorText !== "" && allFavorites.length === 0) return Model.plainText(strings.t("meta.error"), 120)
    if (allFavorites.length === 0) return Model.plainText(strings.t("meta.empty"), 120)
    if (!preview && uplinkSvc.checking) return Model.plainText(strings.t("meta.checking"), 120)
    if (onlineCount + offlineCount > 0) {
      return Model.plainText(
        strings.tn("meta.reachable", allFavorites.length)
          .arg(Commons.I18n.formatNumber(onlineCount))
          .arg(Commons.I18n.formatNumber(allFavorites.length)),
        120
      )
    }
    if (workspaces.length > 1) {
      return Model.plainText(
        strings.tn("meta.summary", allFavorites.length)
          .arg(Commons.I18n.formatNumber(allFavorites.length))
          .arg(Commons.I18n.formatNumber(workspaces.length)),
        120
      )
    }
    return Model.plainText(
      strings.tn("meta.summarySingle", allFavorites.length)
        .arg(Commons.I18n.formatNumber(allFavorites.length)),
      120
    )
  }

  function probeFor(item) {
    var k = Model.probeKey(item)
    return (k !== "" && activeProbes && activeProbes[k]) ? activeProbes[k] : { state: "unknown", latencyMs: -1, reason: "" }
  }

  function showUnreachableError(item, reason) {
    var label = Model.plainText(item ? item.name : "", 64)
    var endpoint = Model.targetEndpoint(item)
    var cleanReason = Model.plainText(reason, 120)
    if (endpoint !== "") {
      connectError = cleanReason !== "" && cleanReason !== "timeout"
        ? Model.plainText(strings.t("error.unreachableDetail").arg(label).arg(endpoint).arg(cleanReason), 220)
        : Model.plainText(strings.t("error.unreachable").arg(label).arg(endpoint), 200)
    } else {
      connectError = Model.plainText(strings.t("error.unreachableSimple").arg(label), 180)
    }
  }

  function wsAccent(colorName) {
    return Qt.color(Model.workspaceColorHex(colorName))
  }

  function protoAccent(protocol) {
    return Qt.color(Model.protocolColorHex(protocol))
  }

  function probeAccent(state) {
    return Qt.color(Model.probeColorHex(state))
  }

  function ensureCursor() {
    if (filteredFavorites.length === 0) {
      hostIndex = 0
      return
    }
    if (hostIndex >= filteredFavorites.length) hostIndex = filteredFavorites.length - 1
    if (hostIndex < 0) hostIndex = 0
  }

  function selectedHost() {
    if (filteredFavorites.length === 0) return null
    ensureCursor()
    return filteredFavorites[hostIndex] || null
  }

  function launchItem(item) {
    if (!item) return
    connectError = ""
    if (preview) {
      var p = probeFor(item)
      if (p.state === "offline") {
        showUnreachableError(item, p.reason)
        return
      }
      close()
      return
    }
    uplinkSvc.requestConnect(item)
  }

  function launchSelected() {
    launchItem(selectedHost())
  }

  function scrollCursorIntoView() {
    if (!panelFlick || !rowsColumn) return
    Qt.callLater(function() {
      if (!panelFlick || !rowsColumn) return
      for (var i = 0; i < rowsColumn.children.length; i++) {
        var child = rowsColumn.children[i]
        if (child && child.hostIdx === root.hostIndex) {
          var margin = Style.space(6)
          var point = child.mapToItem(panelFlick.contentItem, 0, 0)
          var top = point.y
          var bottom = top + child.height
          var viewTop = panelFlick.contentY
          var viewBottom = viewTop + panelFlick.height
          var maxY = Math.max(0, panelFlick.contentHeight - panelFlick.height)
          if (top < viewTop + margin) panelFlick.contentY = Math.max(0, top - margin)
          else if (bottom > viewBottom - margin) panelFlick.contentY = Math.min(maxY, bottom + margin - panelFlick.height)
          break
        }
      }
    })
  }

  implicitWidth: button.implicitWidth
  implicitHeight: button.implicitHeight

  onOpenedChanged: if (opened) {
    cursorActive = false
    hostIndex = 0
    connectError = ""
    if (panelFlick) panelFlick.contentY = 0
    if (!preview) uplinkSvc.refresh()
    Qt.callLater(function() {
      if (loadedPanel) loadedPanel.forceActiveFocus()
    })
  }

  onFilteredFavoritesChanged: ensureCursor()

  onWorkspacesChanged: {
    if (workspaceFilter === "__all__")
      return
    var found = false
    for (var i = 0; i < workspaces.length; i++) {
      if (workspaces[i].key === workspaceFilter) {
        found = true
        break
      }
    }
    if (!found)
      workspaceFilter = "__all__"
  }

  onHostIndexChanged: scrollCursorIntoView()

  Service {
    id: uplinkSvc
    onConnectApproved: root.close()
    onConnectDenied: function(item, reason) {
      root.showUnreachableError(item, reason)
    }
  }

  Commons.ShellIpc {
    target: root.ipcTarget
    function open(): void { root.open() }
    function close(): void { root.close() }
    function show(): void { root.open() }
    function hide(): void { root.close() }
    function toggle(): void { root.toggle() }
    function refresh(): string { uplinkSvc.refresh(); return "ok" }
    function openApp(): string { uplinkSvc.openApp(); return "ok" }
  }

  component HostRow: CursorSurface {
    id: hostRow
    property var hostItem: null
    property int hostIdx: 0
    readonly property string proto: hostItem ? Model.safeProtocol(hostItem.protocol) : "ssh"
    readonly property color pColor: root.protoAccent(proto)
    readonly property var probe: root.probeFor(hostItem)
    readonly property string probeState: probe ? String(probe.state || "unknown") : "unknown"
    readonly property bool isOffline: probeState === "offline"
    readonly property bool isOnline: probeState === "online"
    readonly property bool isChecking: probeState === "checking" || (!root.preview && uplinkSvc.pendingCheckKey !== "" && uplinkSvc.pendingCheckKey === Model.probeKey(hostItem))
    readonly property color stColor: root.probeAccent(isChecking ? "checking" : probeState)
    readonly property string metaText: Model.hostMeta(hostItem)

    hasCursor: root.cursorActive && root.hostIndex === hostIdx
    current: false
    foreground: root.foreground
    implicitHeight: Math.max(hostContent.implicitHeight, connectBtn.implicitHeight) + root.styleSpacing.rowPaddingX

    MouseArea {
      anchors.left: parent.left
      anchors.top: parent.top
      anchors.bottom: parent.bottom
      anchors.right: connectBtn.left
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onEntered: {
        root.cursorActive = true
        root.hostIndex = hostRow.hostIdx
      }
      onClicked: {
        root.hostIndex = hostRow.hostIdx
        root.launchItem(hostRow.hostItem)
      }
    }

    Rectangle {
      id: statusDot
      anchors.left: parent.left
      anchors.leftMargin: Style.space(8)
      anchors.verticalCenter: parent.verticalCenter
      width: Style.space(7)
      height: Style.space(7)
      radius: width / 2
      color: hostRow.stColor
      opacity: hostRow.probeState === "unknown" && !hostRow.isChecking ? 0.35 : 1.0
    }

    BorderSurface {
      id: protoBadge
      anchors.left: statusDot.right
      anchors.leftMargin: Style.space(7)
      anchors.verticalCenter: parent.verticalCenter
      width: Style.space(36)
      height: Style.space(20)
      radius: Math.min(Style.space(4), Style.cornerRadius)
      color: Qt.rgba(hostRow.pColor.r, hostRow.pColor.g, hostRow.pColor.b, 0.16)
      borderSpec: Border.flat(Qt.rgba(hostRow.pColor.r, hostRow.pColor.g, hostRow.pColor.b, 0.48), Style.normalBorderWidth)
      opacity: hostRow.isOffline ? 0.65 : 1.0

      Text {
        anchors.centerIn: parent
        textFormat: Text.PlainText
        text: hostRow.proto.toUpperCase()
        color: hostRow.pColor
        font.family: root.fontFamily
        font.pixelSize: Style.space(9)
        font.bold: true
      }
    }

    Column {
      id: hostContent
      anchors.left: protoBadge.right
      anchors.right: probePill.visible ? probePill.left : connectBtn.left
      anchors.verticalCenter: parent.verticalCenter
      anchors.leftMargin: Style.space(9)
      anchors.rightMargin: Style.space(6)
      spacing: Style.space(1)

      Text {
        width: parent.width
        textFormat: Text.PlainText
        text: Model.plainText(hostRow.hostItem ? hostRow.hostItem.name : "", 80)
        color: root.foreground
        opacity: hostRow.isOffline ? 0.72 : 1.0
        font.family: root.fontFamily
        font.pixelSize: root.styleFont.body
        font.bold: hostRow.hasCursor
        elide: Text.ElideRight
      }

      Text {
        visible: text !== ""
        width: parent.width
        textFormat: Text.PlainText
        text: hostRow.metaText
        color: root.dim
        font.family: root.fontFamily
        font.pixelSize: root.styleFont.caption
        elide: Text.ElideRight
      }
    }

    BorderSurface {
      id: probePill
      visible: hostRow.isOnline || hostRow.isOffline || hostRow.isChecking
      anchors.right: connectBtn.left
      anchors.rightMargin: Style.space(4)
      anchors.verticalCenter: parent.verticalCenter
      width: probeLabel.implicitWidth + Style.space(10)
      height: Style.space(18)
      radius: Math.min(Style.space(4), Style.cornerRadius)
      color: Qt.rgba(hostRow.stColor.r, hostRow.stColor.g, hostRow.stColor.b, 0.14)
      borderSpec: Border.flat(Qt.rgba(hostRow.stColor.r, hostRow.stColor.g, hostRow.stColor.b, 0.36), Style.normalBorderWidth)

      Text {
        id: probeLabel
        anchors.centerIn: parent
        textFormat: Text.PlainText
        text: {
          if (hostRow.isChecking) return "…"
          if (hostRow.isOffline) return strings.t("status.offline")
          const ms = hostRow.probe && hostRow.probe.latencyMs >= 0 ? hostRow.probe.latencyMs : 0
          return strings.t("status.latency").arg(Commons.I18n.formatNumber(ms))
        }
        color: hostRow.stColor
        font.family: root.fontFamily
        font.pixelSize: Style.space(9)
        font.bold: true
      }
    }

    PanelActionButton {
      id: connectBtn
      anchors.right: parent.right
      anchors.rightMargin: Style.space(6)
      anchors.verticalCenter: parent.verticalCenter
      iconText: hostRow.isOffline ? "󰀨" : "󰐊"
      tooltipText: Model.plainText(hostRow.isOffline ? strings.t("status.offline") : strings.t("action.connect"), 80)
      foreground: hostRow.isOffline ? root.probeAccent("offline") : root.foreground
      fontFamily: root.fontFamily
      hasCursor: false
      onHovered: function(on) {
        if (!on) return
        root.cursorActive = true
        root.hostIndex = hostRow.hostIdx
      }
      onClicked: {
        root.hostIndex = hostRow.hostIdx
        root.launchItem(hostRow.hostItem)
      }
    }
  }

  BarIconButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    tooltipText: root.tooltipText
    iconComponent: Component {
      Item {
        Text {
          anchors.centerIn: parent
          textFormat: Text.PlainText
          text: "󰢹"
          color: root.barIconColor
          font.family: root.fontFamily
          font.pixelSize: button.iconSize
        }
      }
    }
    onPressed: function(buttonCode) {
      if (buttonCode === Qt.RightButton) {
        if (!root.preview) uplinkSvc.openApp()
      } else if (buttonCode === Qt.MiddleButton) {
        if (!root.preview) uplinkSvc.refresh()
      } else {
        root.toggle()
      }
    }
  }

  KeyboardPanel {
    id: panel
    anchorItem: button
    owner: root
    bar: root.bar
    open: root.opened
    focusTarget: root.loadedPanel
    contentWidth: panel.fittedContentWidth(Style.space(440))
    contentHeight: panel.fittedContentHeight(Math.min(Style.space(540), panel.loadedContentHeight))

    content: PanelKeyCatcher {
      id: keyCatcher
      property alias panelFlick: panelFlick
      property alias rowsColumn: rowsColumn
      property alias searchInput: searchInput
      implicitHeight: column.implicitHeight
      anchors.fill: parent
      blocked: searchInput.activeFocus
      onMoveRequested: function(dx, dy) {
        if (dy === 0) return
        if (!root.cursorActive) {
          root.cursorActive = true
          return
        }
        if (root.filteredFavorites.length === 0) return
        root.hostIndex = Math.max(0, Math.min(root.filteredFavorites.length - 1, root.hostIndex + dy))
      }
      onActivateRequested: {
        if (root.filteredFavorites.length > 0) root.launchSelected()
      }
      onCloseRequested: {
        if (root.searchQuery !== "") {
          root.searchQuery = ""
          searchInput.text = ""
        } else {
          root.close()
        }
      }
      onTabRequested: function(direction) { root.switchPanel(direction) }

      Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Slash && !searchInput.activeFocus && root.allFavorites.length > 0) {
          searchInput.forceActiveFocus()
          event.accepted = true
        }
      }

      Flickable {
        id: panelFlick
        anchors.fill: parent
        contentWidth: width
        contentHeight: column.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick
        interactive: contentHeight > height
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        Column {
          id: column
          width: panelFlick.width
          spacing: Style.space(12)

          PanelHero {
            id: hero
            width: parent.width
            title: Model.plainText(strings.t("title"), 64)
            meta: root.heroMeta
            foreground: root.foreground
            fontFamily: root.fontFamily
            iconOpacity: root.allFavorites.length > 0 ? 1.0 : 0.65
            iconComponent: Component {
              Text {
                textFormat: Text.PlainText
                text: "󰢹"
                color: root.foreground
                font.family: root.fontFamily
                font.pixelSize: root.styleFont.display
              }
            }
            trailingControl: Component {
              Row {
                spacing: Style.space(4)

                Button {
                  anchors.verticalCenter: parent.verticalCenter
                  iconText: "󰑐"
                  tooltipText: Model.plainText(strings.t("action.refresh"), 80)
                  foreground: root.foreground
                  fontFamily: root.fontFamily
                  enabled: root.preview || (!uplinkSvc.refreshing && !uplinkSvc.checking)
                  onClicked: {
                    root.connectError = ""
                    if (!root.preview) uplinkSvc.refresh()
                  }
                }

                Button {
                  anchors.verticalCenter: parent.verticalCenter
                  iconText: "󰏌"
                  tooltipText: Model.plainText(strings.t("action.openApp"), 80)
                  foreground: root.foreground
                  fontFamily: root.fontFamily
                  onClicked: {
                    if (!root.preview) uplinkSvc.openApp()
                    root.close()
                  }
                }
              }
            }
          }

          BorderSurface {
            visible: root.errorText !== ""
            width: parent.width
            radius: Style.cornerRadius
            color: Style.normalFillFor(root.urgent)
            borderSpec: Border.flat(root.urgent, Style.normalBorderWidth)
            implicitHeight: errText.implicitHeight + Style.space(16)

            Text {
              id: errText
              anchors.left: parent.left
              anchors.right: parent.right
              anchors.verticalCenter: parent.verticalCenter
              anchors.leftMargin: Style.space(10)
              anchors.rightMargin: Style.space(10)
              textFormat: Text.PlainText
              text: root.errorText
              color: root.urgent
              font.family: root.fontFamily
              font.pixelSize: root.styleFont.bodySmall
              wrapMode: Text.WordWrap
            }
          }

          PanelSeparator {
            foreground: root.foreground
          }

          TextField {
            id: searchInput
            visible: root.allFavorites.length > 0
            width: parent.width
            placeholderText: strings.t("search.placeholder")
            foreground: root.foreground
            font.family: root.fontFamily
            onTextChanged: {
              root.searchQuery = text
              root.hostIndex = 0
            }
            Keys.onReturnPressed: {
              if (root.filteredFavorites.length > 0) root.launchSelected()
            }
            Keys.onEscapePressed: {
              if (text !== "") {
                text = ""
                root.searchQuery = ""
              } else {
                searchInput.focus = false
                keyCatcher.forceActiveFocus()
              }
            }
          }

          Flow {
            visible: root.showWorkspaceChips
            width: parent.width
            spacing: Style.space(6)

            Button {
              text: strings.t("filter.all")
              selected: root.workspaceFilter === "__all__"
              foreground: root.foreground
              fontFamily: root.fontFamily
              onClicked: {
                root.workspaceFilter = "__all__"
                root.hostIndex = 0
              }
            }

            Repeater {
              model: root.workspaces
              Button {
                required property var modelData
                readonly property bool activeChip: root.workspaceFilter === modelData.key
                text: Model.plainText(modelData.name, 28)
                selected: activeChip
                foreground: root.foreground
                fontFamily: root.fontFamily
                onClicked: {
                  root.workspaceFilter = modelData.key
                  root.hostIndex = 0
                }
              }
            }
          }

          Column {
            id: rowsColumn
            visible: root.groupedRows.length > 0
            width: parent.width
            spacing: Style.space(6)

            Repeater {
              model: root.groupedRows
              Item {
                id: rowWrapper
                required property var modelData
                readonly property bool isWorkspace: modelData.rowType === "workspace"
                readonly property int hostIdx: isWorkspace ? -1 : modelData.hostIndex
                width: rowsColumn.width
                implicitHeight: isWorkspace ? wsHeader.implicitHeight : hostRowItem.implicitHeight

                Item {
                  id: wsHeader
                  visible: rowWrapper.isWorkspace
                  width: parent.width
                  implicitHeight: Math.max(wsDot.height, wsLabel.implicitHeight) + Style.space(4)

                  Rectangle {
                    id: wsDot
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    width: Style.space(7)
                    height: Style.space(7)
                    radius: width / 2
                    color: root.wsAccent(rowWrapper.modelData.color)
                  }

                  PanelSectionHeader {
                    id: wsLabel
                    anchors.left: wsDot.right
                    anchors.leftMargin: Style.space(7)
                    anchors.verticalCenter: parent.verticalCenter
                    text: Model.plainText(rowWrapper.modelData.name, 48)
                    foreground: root.foreground
                    fontFamily: root.fontFamily
                  }

                  Text {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: Commons.I18n.formatNumber(rowWrapper.modelData.count || 0)
                    color: root.dim
                    font.family: root.fontFamily
                    font.pixelSize: root.styleFont.caption
                  }
                }

                HostRow {
                  id: hostRowItem
                  visible: !rowWrapper.isWorkspace
                  width: parent.width
                  hostItem: rowWrapper.isWorkspace ? null : rowWrapper.modelData.item
                  hostIdx: rowWrapper.hostIdx
                }
              }
            }
          }

          Column {
            visible: root.allFavorites.length === 0 && !uplinkSvc.refreshing
            width: parent.width
            spacing: Style.space(8)

            Text {
              width: parent.width
              textFormat: Text.PlainText
              text: strings.t("empty.title")
              color: root.foreground
              font.family: root.fontFamily
              font.pixelSize: root.styleFont.body
              horizontalAlignment: Text.AlignHCenter
            }

            Text {
              width: parent.width
              textFormat: Text.PlainText
              text: strings.t("empty.body")
              color: root.dim
              font.family: root.fontFamily
              font.pixelSize: root.styleFont.caption
              horizontalAlignment: Text.AlignHCenter
              wrapMode: Text.WordWrap
            }

            Button {
              anchors.horizontalCenter: parent.horizontalCenter
              iconText: "󰏌"
              text: strings.t("action.openApp")
              selected: true
              foreground: root.foreground
              fontFamily: root.fontFamily
              onClicked: {
                if (!root.preview) uplinkSvc.openApp()
                root.close()
              }
            }
          }

          Text {
            visible: root.allFavorites.length > 0 && root.filteredFavorites.length === 0
            width: parent.width
            textFormat: Text.PlainText
            text: strings.t("search.empty")
            color: root.dim
            font.family: root.fontFamily
            font.pixelSize: root.styleFont.bodySmall
            horizontalAlignment: Text.AlignHCenter
          }
        }
      }
    }
  }
}
