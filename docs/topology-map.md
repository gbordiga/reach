# Topology Map View — UI/UX & Architecture Spec

Status: **Draft** (design exploration, planned as a separate PR after Discovery)

This spec defines the **UI, UX, visual language, and architecture** for a modern, theme-native, slightly futuristic **Topology / Map view** of the active workspace's curated hosts. It is intentionally separated from [Built-in Host Discovery](discovery.md): **Topology (`Map`)** shows only curated workspace hosts and relationships—never unimported LAN noise.

---

## 1. Goals & Non-goals

### Goals
- Add a crisp, theme-native **flow/graph view** of the active workspace with four lenses: **`Groups`**, **`Subnets`**, **`Protocols`**, and **`Credentials`**.
- Keep the canvas calm, fast, and readable at **100–300 hosts** in both dark (`tokyo-night`, Windows Dark) and light (`flexoki-light`, Windows Light) themes.
- Reuse existing Uplink primitives: `Theme`, `IconGlyph`, `ProtocolBadge`, `ToolTipStyle`, `i18n/{en,it,da}.json`, RTL mirroring, and O(1) live probe bindings (`probeRevision`, `probeStateFor`, `probeLatencyFor`, `sectionOnlineCount`).
- Offer one subtle bridge to [Discovery](discovery.md): a compact **`Discover…`** button in the toolbar (no ghost nodes cluttering the topology canvas).

### Non-goals
- No network scanning inside the graph renderer (handled by `DiscoverDialog` in [discovery.md](discovery.md)).
- No heavy external graph/UI libraries (no WebView/HTML canvas, no Electron/D3, no Graphviz runtime).
- No mutation of `uplink.workspace/v2` files in Phase 1 (explicit host→host links are a Phase 3 opt-in).

---

## 2. Navigation & Window Layout (UI/UX)

### Solving the 3-tab sidebar crowding problem
Today the sidebar has a 2-way segmented toggle: `Hosts | Credentials`. Adding a third word (`Map`) risks crowding narrow tiled splits (`win.compactWidth < 1040` and `win.ultraCompact < 840`).

**Recommended layout:**
- Normal width: `[Hosts] [Credentials] [Map]`
- Compact / narrow split: icon-only segmented buttons with theme-aware tooltips
- Shortcuts: `V` toggles `Hosts ↔ Credentials` (preserved), `G` toggles `Map` (returns to previous list view on second press), `1`–`5` protocol filters continue to work in `Map`.

### Full window wireframe (Map mode)

```text
+--------------------+--------------------------------------------------------------+
| Uplink             | [ Search / filter...  / ]  [Lens: Groups ▾]   [Discover…]    |
| [Production ▾]     +--------------------------------------------------------------+
| [Hosts][Cred][Map] |                                                              |
|                    |          (Production)                                        |
| FILTERS / QUICK    |            /      |        \                                 |
|  All hosts      9  |   [● prod-app]  [● PVE]   [● win-ws-04]                      |
|  Favorites      3  |    SSH · 12ms   WEB·4ms    RDP · 6ms                         |
|                    |                                                              |
| GROUPS             |                                     +----------------------+ |
|  v Cloud        3  |                                     | prod-app-01          | |
|    Production   3  |                                     | SSH · Online (12 ms) | |
|  v Lab          3  |                                     | deploy@10.10.20.11   | |
|                    |                                     | Group: Production    | |
|                    |  [−][100%][+][Fit]  [Flow: On]      | [Connect] [Check]    | |
| v0.9.25   [⚙] [?]  |                                     | [Edit] [Copy]        | |
+--------------------+--------------------------------------------------------------+
```

Key UX principles:
- **Reuses existing chrome**: left sidebar, top search bar, filters, and bottom utility row stay in place—only the center pane swaps between `HostListPane`, `CredentialsPane`, and `GraphPane`.
- **Single-purpose contextual drawer**: clicking any node opens a compact floating **Inspector card** on the right edge (over the canvas, dismissible with `Esc` or clicking empty space). No permanent 3-column squeeze.
- **No discovered-host clutter**: only saved hosts appear on the canvas; clicking **`Discover…`** opens the separate triage inbox dialog.

---

## 3. Graph Lenses (What the Edges Mean)

| Lens | Hierarchy / Edges | Best For |
| --- | --- | --- |
| **Groups** *(default)* | `Workspace → Group → Subgroup → Host` | Everyday overview matching the sidebar tree |
| **Subnets** | `Network → IPv4/IPv6 CIDR → Host` | Seeing LAN layout and grouping hosts by subnet |
| **Protocols** | `Workspace → SSH / RDP / VNC / Web → Host` | Attack surface / service overview |
| **Credentials** | `Credential → Group/Host (inherit / linked / custom)` | Impact analysis before rotating a password or SSH key |

*(Future Phase 3: optional **Topology** lens using explicit `parentHostId` / `links` relationships in `uplink.workspace/v2` such as `Firewall → Switch → Hypervisor → VM` or bastion/jump hosts.)*

---

## 4. Visual Language (Modern / Futuristic, Theme-Native)

### Node types

```text
Saved Host Node                 Group / Subnet / Protocol Hub
+------------------------+      +----------------------+
| [icon] prod-app-01   ● |      | ▾ 192.168.10.0/24    |
| deploy@10.10.20.11     |      | ● 5/8 online         |
| [SSH]  12 ms           |      +----------------------+
+------------------------+
```

- **Saved Host**: solid surface (`lighter_background`), 1px border (`borderColor`), device category icon (`IconGlyph`), name, condensed target (`user@host` or `host:port`), `ProtocolBadge`, live status dot + latency.
- **Hub (Group / Subnet / Protocol / Credential)**: compact capsule showing label and `online/total` counter (using `sectionOnlineCount`). Clicking the chevron collapses/expands the branch.

### Edge & flow states

| State | Visual Style | Animation |
| --- | --- | --- |
| `online` | Solid curved Bézier (`okColor` or `accent` at subtle opacity) | Soft traveling pulse dot from hub → host (throttled, visible edges only) |
| `checking` | Solid `accent` curve | Subtle breathing opacity pulse |
| `offline` | Thin dashed `dangerColor` curve | Static (no pulse) |
| `unknown` | Hairline `dividerColor` curve | Static |
| `credential inherit` | Thin curve colored by source kind (`inherit` / `linked` / `custom`) | Highlighted only when a credential or host is selected |

### Focus & dimming
- Hovering or selecting a node highlights its connected path (ancestors + descendants, or credential ↔ hosts) and dims unrelated nodes/edges to ~35% opacity.
- Respects a **`Flow: On/Off`** toggle in the bottom-right canvas bar (and pauses all animations automatically when the window is inactive or hidden).

### Controls overlay
- Zoom out `[−]`, percentage readout `[100%]`, zoom in `[+]`, `[Fit]`
- `[Flow]` toggle (animated pulses on/off)
- Compact **Minimap** shown automatically only when visible nodes > 35 (toggleable)
- **Legend** popover explaining hub vs host nodes and edge colors

---

## 5. Interaction Model

| Action | Behavior |
| --- | --- |
| Drag empty canvas | Pan |
| Mouse wheel | Zoom centered on cursor |
| Click node | Select node, highlight path, open floating Inspector drawer |
| Double-click host | Launch connection immediately (SSH / RDP / VNC / Web) |
| Right-click host | Context menu: `Connect`, `Check`, `Edit`, `Copy target`, `Favorite`, `Focus branch` |
| Right-click hub | Context menu: `Collapse/Expand`, `Check branch` |
| `F` / `Ctrl+0` | Fit graph to view |
| `Esc` | Close inspector drawer → clear selection |
| `Enter` / `Space` | Launch selected host |

---

## 6. Architecture & Performance Strategy

### Proposed C++ modules (inside `uplink_core`)
- `src/graph_layout.{h,cpp}` — pure C++ hierarchical / layered layout calculator (outputs positioned nodes & cubic Bézier control points; zero QML layout loops).
- `src/GraphPane.qml` — pan/zoom viewport, edge renderer (`QtQuick.Shapes` or `QQuickPaintedItem`), pooled/culled node delegates, floating inspector drawer, and controls overlay.

### Performance targets (100–300 nodes)
- **Layout time**: < 5 ms in C++ for 300 nodes.
- **Probe updates**: reuse `probeRevision` / `probeStateFor()` / `probeLatencyFor()` / `sectionOnlineCount()` — **zero full graph rebuilds** on probe completion.
- **Viewport culling**: animate flow dots and render full node cards only for items inside the visible viewport + margin.
- **Background throttling**: stop flow animation frames when window is unfocused/minimized or `Flow` is off.

---

## 7. Phased Delivery Plan

| Phase | Scope |
| --- | --- |
| **Phase 1 — Graph MVP** | `Map` view with `Groups`, `Subnets`, `Protocols`, `Credentials` lenses; C++ layout; pan/zoom/fit; live probe colors & latencies; highlight/dim; inspector drawer + double-click launch. |
| **Phase 2 — Polish** | Subtle animated flow pulses, minimap (> 35 nodes), legend popover, branch focus. |
| **Phase 3 — Custom Topology** | Optional `parentHostId` / `links` fields in `uplink.workspace/v2` for explicit host→host connections (`Firewall → Switch → Hypervisor → VM`). |

---

## 8. Open UX Decisions to Confirm

1. **Default lens when opening `Map`**: `Groups` (matches sidebar) or `Subnets` (IP overview)?
2. **Sidebar navigation**: 3rd segment inside `[Hosts | Credentials | Map]` vs a compact map icon button next to the workspace switcher / search bar?
