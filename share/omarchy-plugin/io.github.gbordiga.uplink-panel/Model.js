.pragma library

var MAX_ITEMS = 200
var MAX_WORKSPACES = 40

function plainText(value, limit) {
  var text = String(value === undefined || value === null ? "" : value)
  text = text.replace(/[\u0000-\u001f\u007f]+/g, " ")
  text = text.replace(/<[^>]*>/g, "")
  text = text.replace(/[<>]/g, "")
  text = text.replace(/\s+/g, " ").trim()
  if (limit && limit > 0 && text.length > limit)
    text = text.slice(0, limit - 1).trim() + "…"
  return text
}

function safeId(value) {
  return /^[A-Za-z0-9._:][A-Za-z0-9._:-]{0,127}$/.test(String(value || ""))
}

function workspaceRef(item) {
  if (!item) return ""
  var id = String(item.workspaceId || "")
  if (id !== "" && id.indexOf("\u0000") === -1) return id
  var slug = String(item.workspaceSlug || "")
  return /^[A-Za-z0-9._-]{1,64}$/.test(slug) ? slug : ""
}

function workspaceArgs(item) {
  var ref = workspaceRef(item)
  return ref === "" ? [] : ["--workspace=" + ref]
}

function safeProtocol(value) {
  var p = String(value || "").toLowerCase()
  if (p === "ssh" || p === "rdp" || p === "vnc" || p === "web") return p
  return "ssh"
}

function safeColorName(value) {
  var c = String(value || "").toLowerCase()
  if (c === "green" || c === "orange" || c === "red" || c === "cyan" || c === "magenta" || c === "blue")
    return c
  return "blue"
}

function workspaceColorHex(name) {
  switch (safeColorName(name)) {
  case "green": return "#587539"
  case "orange": return "#b15c00"
  case "red": return "#e0265c"
  case "cyan": return "#007197"
  case "magenta": return "#9854f1"
  default: return "#2a74d8"
  }
}

function protocolColorHex(protocol) {
  switch (safeProtocol(protocol)) {
  case "ssh": return "#587539"
  case "rdp": return "#2a74d8"
  case "vnc": return "#b15c00"
  case "web": return "#007197"
  default: return "#2a74d8"
  }
}

function probeColorHex(state) {
  switch (String(state || "")) {
  case "online": return "#587539"
  case "offline": return "#e0265c"
  case "checking": return "#2a74d8"
  default: return "#808080"
  }
}

function probeKey(item) {
  if (!item) return ""
  return JSON.stringify([workspaceRef(item), String(item.id || "")])
}

function hasProxyJump(item) {
  if (!item || safeProtocol(item.protocol) !== "ssh") return false
  return /(-J\b|ProxyJump)/i.test(String(item.extraArgs || ""))
}

function sanitizeFavorites(rawList) {
  if (!Array.isArray(rawList)) return []
  var out = []
  var limit = Math.min(rawList.length, MAX_ITEMS)
  for (var i = 0; i < limit; i++) {
    var item = rawList[i]
    if (!item || typeof item !== "object") continue
    var id = String(item.id || "")
    if (!safeId(id)) continue
    out.push({
      id: id,
      name: plainText(item.name || item.host, 80),
      protocol: safeProtocol(item.protocol),
      host: plainText(item.host, 128),
      port: Math.max(0, Math.min(65535, parseInt(String(item.port || 0), 10) || 0)),
      group: plainText(item.group, 80),
      extraArgs: plainText(item.extraArgs, 160),
      displayTarget: plainText(item.displayTarget || item.host, 128),
      workspaceId: String(item.workspaceId || ""),
      workspaceSlug: String(item.workspaceSlug || ""),
      workspaceName: plainText(item.workspaceName || "Default", 64),
      workspaceColor: safeColorName(item.workspaceColor)
    })
  }
  return out
}

function collectWorkspaces(items) {
  var seen = Object.create(null)
  var out = []
  var list = Array.isArray(items) ? items : []
  for (var i = 0; i < list.length && out.length < MAX_WORKSPACES; i++) {
    var item = list[i]
    if (!item) continue
    var key = workspaceRef(item) || item.workspaceName
    if (seen[key]) continue
    seen[key] = true
    out.push({
      key: key,
      name: plainText(item.workspaceName || key, 64),
      color: safeColorName(item.workspaceColor)
    })
  }
  return out
}

function filterFavorites(items, workspaceKey, query) {
  var list = Array.isArray(items) ? items : []
  var ws = String(workspaceKey || "")
  var q = String(query || "").trim().toLowerCase()
  var out = []
  for (var i = 0; i < list.length; i++) {
    var item = list[i]
    if (!item) continue
    var itemWs = workspaceRef(item) || item.workspaceName
    if (ws !== "" && ws !== "__all__" && itemWs !== ws) continue
    if (q !== "") {
      var hay = (item.name + " " + item.displayTarget + " " + item.host + " " + item.group + " " + item.protocol + " " + item.workspaceName).toLowerCase()
      if (hay.indexOf(q) === -1) continue
    }
    out.push(item)
  }
  return out
}

function buildRows(items) {
  var list = Array.isArray(items) ? items : []
  var rows = []
  var lastKey = null
  var flatIdx = 0
  for (var i = 0; i < list.length; i++) {
    var item = list[i]
    if (!item) continue
    var wsKey = workspaceRef(item) || item.workspaceName
    if (wsKey !== lastKey) {
      var count = 0
      for (var j = i; j < list.length; j++) {
        var next = list[j]
        var nextKey = next ? (workspaceRef(next) || next.workspaceName) : ""
        if (nextKey !== wsKey) break
        count += 1
      }
      rows.push({
        rowType: "workspace",
        wsKey: wsKey,
        name: item.workspaceName,
        color: item.workspaceColor,
        count: count
      })
      lastKey = wsKey
    }
    rows.push({
      rowType: "host",
      hostIndex: flatIdx,
      item: item
    })
    flatIdx += 1
  }
  return rows
}

function hostMeta(item) {
  if (!item) return ""
  var parts = []
  var target = plainText(item.displayTarget || item.host, 96)
  if (target !== "") parts.push(target)
  var group = plainText(item.group, 48)
  if (group !== "") parts.push(group)
  return parts.join(" · ")
}

function targetEndpoint(item) {
  if (!item) return ""
  var h = plainText(item.host, 128)
  var p = parseInt(String(item.port || 0), 10) || 0
  if (h !== "" && p > 0) return h + ":" + String(p)
  return h
}

function tooltip(count, wsCount, baseTitle, emptyLabel, summaryLabel) {
  if (!count || count <= 0)
    return plainText(baseTitle + " · " + emptyLabel, 160)
  return plainText(summaryLabel, 160)
}
