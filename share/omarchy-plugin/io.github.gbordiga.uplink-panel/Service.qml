import QtQuick
import Quickshell
import Quickshell.Io
import "Model.js" as Model

Item {
  id: root

  property var favorites: []
  property var probeStates: ({})
  property bool ready: false
  property bool ok: true
  property bool refreshing: false
  property bool checking: false
  property string pendingCheckKey: ""
  property var pendingItem: null
  property string lastError: ""
  property bool _pollTimedOut: false
  property string _output: ""
  property string _stderr: ""
  property string _checkOutput: ""
  property string _singleOutput: ""

  signal connectDenied(var item, string reason)
  signal connectApproved(var item)

  function probeFor(item) {
    var k = Model.probeKey(item)
    return (k !== "" && probeStates && probeStates[k]) ? probeStates[k] : { state: "unknown", latencyMs: -1, reason: "" }
  }

  function refresh() {
    if (listProcess.running) return
    _output = ""
    _stderr = ""
    _pollTimedOut = false
    refreshing = true
    pollWatchdog.restart()
    listProcess.command = ["uplink", "list", "--all-workspaces", "--favorites", "--json"]
    listProcess.running = true
  }

  function checkAllFavorites() {
    if (checkProcess.running) return
    if (!favorites || favorites.length === 0) {
      probeStates = ({})
      checking = false
      return
    }
    var initial = {}
    for (var i = 0; i < favorites.length; i++) {
      var k = Model.probeKey(favorites[i])
      if (k !== "")
        initial[k] = { state: "checking", latencyMs: -1, reason: "" }
    }
    probeStates = initial
    checking = true
    _checkOutput = ""
    checkWatchdog.restart()
    checkProcess.command = ["uplink", "check", "--all-workspaces", "--favorites", "--timeout", "1200", "--json"]
    checkProcess.running = true
  }

  function applyCheckResults(raw) {
    var parsed
    try {
      parsed = JSON.parse(String(raw || "").trim())
    } catch (e) {
      return
    }
    if (!Array.isArray(parsed)) return
    var next = {}
    for (var oldKey in probeStates) {
      if (Object.prototype.hasOwnProperty.call(probeStates, oldKey))
        next[oldKey] = probeStates[oldKey]
    }
    for (var i = 0; i < parsed.length; i++) {
      var r = parsed[i]
      if (!r || !r.id) continue
      var k = Model.probeKey(r)
      next[k] = {
        state: r.online === true ? "online" : "offline",
        latencyMs: typeof r.latencyMs === "number" ? Math.round(r.latencyMs) : -1,
        reason: Model.plainText(r.reason, 160)
      }
    }
    probeStates = next
  }

  function clearError() {
    lastError = ""
  }

  function requestConnect(item) {
    if (!item || !Model.safeId(item.id)) return
    // SSH with ProxyJump may not be directly reachable via TCP probe.
    if (Model.hasProxyJump(item)) {
      connectHost(item)
      connectApproved(item)
      return
    }
    var p = probeFor(item)
    if (p.state === "offline") {
      connectDenied(item, p.reason || "")
      return
    }
    if (p.state === "online") {
      connectHost(item)
      connectApproved(item)
      return
    }
    // Probe is still running or unknown: perform a quick single-host check before launching.
    if (singleCheckProcess.running) return
    pendingItem = item
    pendingCheckKey = Model.probeKey(item)
    _singleOutput = ""
    var args = ["uplink", "check"].concat(Model.workspaceArgs(item))
    args.push("--timeout")
    args.push("1500")
    args.push("--json")
    args.push("--")
    args.push(String(item.id))
    singleWatchdog.restart()
    singleCheckProcess.command = args
    singleCheckProcess.running = true
  }

  function connectHost(item) {
    if (!item || !Model.safeId(item.id)) return false
    var args = ["uplink", "open"].concat(Model.workspaceArgs(item))
    args.push("--connect")
    args.push(String(item.id))
    Quickshell.execDetached(args)
    return true
  }

  function openApp() {
    Quickshell.execDetached(["uplink"])
  }

  Timer {
    id: pollWatchdog
    interval: 8000
    repeat: false
    onTriggered: {
      if (!listProcess.running) return
      root._pollTimedOut = true
      listProcess.running = false
      root.refreshing = false
      root.ready = true
      root.ok = false
      root.lastError = "timeout"
    }
  }

  Timer {
    id: checkWatchdog
    interval: 6000
    repeat: false
    onTriggered: {
      if (!checkProcess.running) return
      checkProcess.running = false
      root.checking = false
    }
  }

  Timer {
    id: singleWatchdog
    interval: 4000
    repeat: false
    onTriggered: {
      if (!singleCheckProcess.running) return
      singleCheckProcess.running = false
      var item = root.pendingItem
      root.pendingItem = null
      root.pendingCheckKey = ""
      if (item) root.connectDenied(item, "timeout")
    }
  }

  Process {
    id: listProcess
    running: false
    command: []
    stdout: StdioCollector { id: listStdout; waitForEnd: true; onStreamFinished: root._output = text }
    stderr: StdioCollector { id: listStderr; waitForEnd: true; onStreamFinished: root._stderr = text }
    onExited: function(exitCode) {
      pollWatchdog.stop()
      if (root._pollTimedOut) {
        root._pollTimedOut = false
        return
      }
      root.refreshing = false
      root.ready = true
      if (exitCode !== 0) {
        root.ok = false
        var errText = Model.plainText(listStderr.text || root._stderr, 160)
        root.lastError = errText !== "" ? errText : "uplink_missing"
        return
      }
      var raw = String(listStdout.text || root._output || "").trim()
      if (raw === "") {
        root.ok = true
        root.favorites = []
        root.probeStates = ({})
        root.lastError = ""
        return
      }
      try {
        var parsed = JSON.parse(raw)
        root.favorites = Model.sanitizeFavorites(parsed)
        root.ok = true
        root.lastError = ""
        root.checkAllFavorites()
      } catch (e) {
        root.ok = false
        root.lastError = "parse_error"
      }
    }
  }

  Process {
    id: checkProcess
    running: false
    command: []
    stdout: StdioCollector { id: checkStdout; waitForEnd: true; onStreamFinished: root._checkOutput = text }
    onExited: function(exitCode) {
      checkWatchdog.stop()
      root.checking = false
      // `uplink check` returns exit code 1 when any host is offline while still emitting JSON.
      var raw = String(checkStdout.text || root._checkOutput || "").trim()
      if (raw !== "") root.applyCheckResults(raw)
    }
  }

  Process {
    id: singleCheckProcess
    running: false
    command: []
    stdout: StdioCollector { id: singleStdout; waitForEnd: true; onStreamFinished: root._singleOutput = text }
    onExited: function(exitCode) {
      singleWatchdog.stop()
      var item = root.pendingItem
      var key = root.pendingCheckKey
      root.pendingItem = null
      root.pendingCheckKey = ""
      if (!item) return
      var raw = String(singleStdout.text || root._singleOutput || "").trim()
      var online = false
      var latencyMs = -1
      var reason = ""
      try {
        var parsed = JSON.parse(raw)
        if (Array.isArray(parsed)) {
          var result = parsed.find(function(entry) { return entry && entry.id === item.id })
          if (result) {
            online = result.online === true
            latencyMs = typeof result.latencyMs === "number" ? Math.round(result.latencyMs) : -1
            reason = Model.plainText(result.reason, 160)
          }
        }
      } catch (e) {
        online = false
      }
      var next = {}
      for (var oldKey in root.probeStates) {
        if (Object.prototype.hasOwnProperty.call(root.probeStates, oldKey))
          next[oldKey] = root.probeStates[oldKey]
      }
      if (key !== "") {
        next[key] = {
          state: online ? "online" : "offline",
          latencyMs: latencyMs,
          reason: reason
        }
        root.probeStates = next
      }
      if (online) {
        root.connectHost(item)
        root.connectApproved(item)
      } else {
        root.connectDenied(item, reason)
      }
    }
  }
}
