import QtQuick
import Quickshell
import Quickshell.Io
import "Model.js" as Model

Item {
  id: root

  property var favorites: []
  property bool ready: false
  property bool ok: true
  property bool refreshing: false
  property string lastError: ""
  property string _output: ""
  property string _stderr: ""

  function refresh() {
    if (listProcess.running) return
    _output = ""
    _stderr = ""
    refreshing = true
    pollWatchdog.restart()
    listProcess.command = ["reach", "list", "--all-workspaces", "--favorites", "--json"]
    listProcess.running = true
  }

  function clearError() {
    lastError = ""
  }

  function connectHost(item) {
    if (!item || !Model.safeId(item.id)) return false
    var args = ["reach", "open"]
    if (item.workspaceSlug && Model.safeSlug(item.workspaceSlug)) {
      args.push("--workspace")
      args.push(String(item.workspaceSlug))
    }
    args.push("--connect")
    args.push(String(item.id))
    Quickshell.execDetached(args)
    return true
  }

  function openApp() {
    Quickshell.execDetached(["reach"])
  }

  Timer {
    id: pollWatchdog
    interval: 8000
    repeat: false
    onTriggered: {
      if (!listProcess.running) return
      listProcess.running = false
      root.refreshing = false
      root.ready = true
      root.ok = false
      root.lastError = "timeout"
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
      root.refreshing = false
      root.ready = true
      if (exitCode !== 0) {
        root.ok = false
        var errText = Model.plainText(listStderr.text || root._stderr, 160)
        root.lastError = errText !== "" ? errText : "reach_missing"
        return
      }
      var raw = String(listStdout.text || root._output || "").trim()
      if (raw === "") {
        root.ok = true
        root.favorites = []
        root.lastError = ""
        return
      }
      try {
        var parsed = JSON.parse(raw)
        root.favorites = Model.sanitizeFavorites(parsed)
        root.ok = true
        root.lastError = ""
      } catch (e) {
        root.ok = false
        root.lastError = "parse_error"
      }
    }
  }
}
