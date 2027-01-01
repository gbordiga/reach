# Built-in Host Discovery — UI/UX & Architecture Spec

Status: **Implementing** (Phase 1 MVP in dedicated PR)

This spec defines the **UI, UX, safety model, fingerprinting, and technical architecture** for Uplink's built-in, zero-`nmap` LAN host discovery. It is intentionally separated from the [Topology Map spec](topology-map.md): **Discovery** is an on-demand *triage/inbox* workflow, whereas **Topology (`Map`)** visualizes curated workspace hosts.

---

## 1. Goals & Non-goals

### Goals
- Provide **built-in, MIT-compatible, cross-platform host discovery** (Linux/Omarchy + Windows) focused on Uplink's four protocols: **SSH, RDP, VNC, and Web**.
- Deduplicate findings **per IP address** so multi-protocol hosts (e.g., SSH `:22` + Proxmox Web `:8006`) appear as a single row with multiple protocol badges.
- Perform **explainable auto-classification** into Uplink's existing 17 `deviceType` categories, showing *why* a device was suggested.
- Keep discovery **completely separate from `uplink.workspace/v2` files** until the user explicitly imports hosts.
- Reuse existing Uplink primitives: `Theme`, `IconGlyph`, `ProtocolBadge`, `DeviceTypePicker`, `i18n/{en,it,da}.json`, RTL mirroring, `tcp_probe` async patterns, and coalesced UI updates.

### Non-goals
- **No `nmap` dependency** (neither linked nor invoked as a CLI).
- No graph/canvas rendering inside Discovery (see [topology-map.md](topology-map.md)).
- No intrusive scanning of public IPs or large subnets without explicit confirmation.
- No credential guessing, login attempts, or silent modification of workspace JSON files.

---

## 2. Entry Points & UI Layout (Triage Inbox)

Discovery lives as a dedicated **`DiscoverDialog`** modal—reachable without opening any extra view:
- **Toolbar / sidebar trigger**: compact radar/search-network icon button (or menu item under **`+ New` / `New host`**) opening `DiscoverDialog`.
- **Keyboard shortcut** (optional): `Ctrl+Shift+D` opens `DiscoverDialog`.

### Dialog wireframe

```text
+-----------------------------------------------------------------------------+
| Discover hosts                                                          [×] |
| Find SSH, RDP, VNC, and Web services on your local network.                 |
+-----------------------------------------------------------------------------+
| Subnet: [ 192.168.10.0/24 (eth0) ▾ ]  [ ] Extended ports  [Scan] / [Stop]   |
| Extra ports: [ 2222, 3390        ]                                          |
| --------------------------------------------------------------------------- |
| [████████████░░░░░░░░]  Scanning 192.168.10.0/24 · 142/254 · 12 found       |
| --------------------------------------------------------------------------- |
| [All (12)] [New (7)] [Extra port (2)] [Saved (2)] [Hidden (1)]  [Filter...] |
| --------------------------------------------------------------------------- |
| [x] [icon] pve-lab-02             [SSH] [WEB]     Hypervisor       NEW      |
|     192.168.10.20 · Proxmox · :22, :8006 · 2 ms   port 8006, CN=pve-lab-02  |
| [x] [icon] win-ws-04              [RDP]           Workstation      NEW      |
|     192.168.10.31 · Dell · :3389 · 4 ms           port 3389, CN=WIN-WS-04   |
| [ ] [icon] prod-app-01            [SSH] [+WEB]    Server        EXTRA PORT  |
|     192.168.10.11 · Matches existing host · :443  TLS CN=prod-app-01        |
| [ ] [icon] office-printer         [—]             Printer          NEW      |
|     192.168.10.50 · HP · :9100 · 3 ms             port 9100, OUI=HP         |
| --------------------------------------------------------------------------- |
| Group: [ Lab ▾ ]   2 selected                [Hide selected] [Import (2)]   |
+-----------------------------------------------------------------------------+
```

Key UX principles:
- **Action-oriented table/list**: scannable at a glance with status pills (`NEW`, `EXTRA PORT`, `SAVED`, `HIDDEN`), protocol badges, device icon, and one-line classification evidence.
- **Filter tabs**: `All`, `New`, `Extra port` (saved IP exposing a new protocol), `Saved`, and `Hidden` (ignored devices so users can always restore them).
- **Non-blocking async scan**: UI remains responsive throughout; results update in coalesced batches (60–100 ms) so rows never flicker or reset scroll.
- **One-click import**: selecting rows and clicking **`Import (N)`** creates the corresponding host entries in the selected group (one entry per Uplink protocol found on that IP, or selectable via expandable detail/checkboxes per row).
- **Ignore / Restore**: noisy devices (TVs, printers, IoT) can be hidden per workspace and restored anytime from the `Hidden` tab.

---

## 3. Port Profiles & Safety Model

### Default port profile — Uplink protocols
Fast (~2–4 s for a `/24` LAN with ~64 concurrent async sockets and 400 ms timeout):
- **SSH**: `22`
- **RDP**: `3389`
- **VNC**: `5900`
- **Web / Admin consoles**: `80`, `443`, `8006` (Proxmox), `8443`, `9443` (Portainer/admin), `5000`/`5001` (Synology DSM)
- **Extra ports**: user-editable comma-separated list (e.g., `2222, 3390, 5901`).

### Optional toggle — Extended device ports
Adds non-Uplink infra/IoT discovery ports for richer classification:
- `445` (SMB/NAS), `554` (RTSP camera), `631` / `9100` (printer), `161` (SNMP), `502` (Modbus/industrial), `8291` (MikroTik WinBox).

### Guardrails
- **Auto-detected local interfaces** via `QNetworkInterface` (active non-loopback IPv4 subnets).
- **Private/RFC1918 bias**: automatic discovery (Phase 2) only scans local RFC1918 subnets ≤ `/24`.
- **Size guard**:
  - Subnets with `≤ 256` usable hosts (e.g., `/24`–`/30`): scan immediately.
  - Larger subnets (e.g., `/23`–`/21`, up to 2048 hosts): show an explicit confirmation warning with host count before scanning.
  - Hard cap in MVP: reject ranges larger than `/20` (4096 hosts) with a clear error message.
- **Zero authentication**: discovery never sends credentials, never writes to keyring, and never modifies existing saved hosts without explicit user confirmation.

---

## 4. Lightweight Fingerprinting & Explainable Auto-Classification

All fingerprinting is **pure Qt 6 (`Qt6::Network`) + small static tables**, zero `nmap`, MIT-clean:

| Signal | Mechanism | Cost | Example Output |
| --- | --- | --- | --- |
| **MAC / Vendor (OUI)** | `/proc/net/arp` (Linux) / `GetIpNetTable2` (Windows) + compact compiled OUI table | Instant, no root | `Synology`, `Ubiquiti`, `MikroTik`, `Raspberry Pi`, `VMware`, `Proxmox` |
| **Reverse DNS (PTR)** | `QHostInfo::lookupHost` (async) | Low | `pve-node-02.lab.local` |
| **SSH banner** | Read first line (`SSH-2.0-...`) on `QTcpSocket` and close | Very low | `OpenSSH`, `Dropbear`, `Cisco`, `RouterOS` |
| **VNC banner** | Read first line (`RFB 003.00x`) and close | Very low | Confirms VNC server |
| **RDP handshake** | X.224 Connection Request + TLS peer cert subject CN | Low | Confirms RDP, extracts Windows hostname |
| **Web TLS cert + HTTP** | `QSslSocket` cert (`CN`, `O`, `Issuer`) + HTTP `Server:` header + `<title>` (first 8 KB only) | Low | `Proxmox VE`, `VMware ESXi`, `pfSense`, `OPNsense`, `Portainer`, `UniFi`, `iDRAC`, `iLO` |
| **mDNS / DNS-SD** *(Phase 2)* | Optional single-header C lib `mjansson/mdns` (Public Domain / Unlicense) | Passive / low | `_ssh._tcp`, `_rfb._tcp`, `_smb._tcp`, `_ipp._tcp` |
| **SSDP / UPnP** *(Phase 2)* | Native `QUdpSocket` multicast | Passive / low | Routers, smart switches, cameras, NAS |

### Explainable weighted scoring
Each signal contributes points toward one of Uplink's 17 `deviceType` categories plus a short human-readable **evidence entry**. The highest score above a minimum threshold wins (with sensible fallback to `server` when SSH/Web is open, `desktop`/`workstation` when only RDP/VNC is open, or `generic` otherwise).

```text
Example: 192.168.10.20
  +50  hypervisor  (port 8006 open)
  +40  hypervisor  (TLS CN contains "pve" / title "Proxmox Virtual Environment")
  +10  server      (SSH banner "SSH-2.0-OpenSSH")
  → Suggested type: Hypervisor (high confidence)
  → Protocols: Web (https://192.168.10.20:8006), SSH (192.168.10.20:22)
  → Evidence: port 8006, CN=pve-lab-02, OpenSSH
```

---

## 5. Data Separation & Persistence

To keep Git-synced and shared `uplink.workspace/v2` files clean:
- **`~/.config/uplink/workspaces/<slug>.json`**: unchanged until the user clicks **`Import`**.
- **`~/.config/uplink/state.json`** *(local per-machine, `0600`)*: stores per-workspace discovery preferences and ignored hosts:
  ```json
  "discoverySettings": {
    "<workspaceId>": {
      "extendedPorts": false,
      "customPorts": [],
      "ignoredHosts": ["aa:bb:cc:dd:ee:ff", "192.168.10.99"]
    }
  }
  ```
- *(Phase 2)* Per-workspace passive/active auto-scan cadence (`passiveEnabled`, `activeAutoScan`, `scanIntervalMinutes`) lives in the same `state.json` block, paused automatically when the window is hidden or minimized.

---

## 6. Architecture

### C++ modules (inside `uplink_core`)
- `src/discovery_fingerprint.{h,cpp}`
  - CIDR parsing & expansion (`parseCidr`, `localSubnets`, `isPrivateIpv4`)
  - ARP/neighbor reader (`readArpTable`: Linux `/proc/net/arp`, Windows `GetIpNetTable2`)
  - Compact static OUI vendor lookup (`lookupOuiVendor`)
  - Lightweight protocol fingerprinting (SSH/VNC banner, RDP X.224/TLS CN, Web TLS cert + `Server:` header + HTML `<title>`)
  - Explainable `deviceType` classifier (`classifyDiscoveredHost`)
- `src/discovery_service.{h,cpp}`
  - Async subnet scanner with bounded concurrency (`64` sockets), per-probe timeout (`400 ms`), cancel support, progress tracking, PTR lookups, and 80 ms coalesced result notifications.
  - IP-keyed result aggregation with multi-protocol badges and evidence list.
  - Cross-references results against active workspace connections (`new`, `extra_port`, `saved`, `hidden`).
- `src/DiscoverDialog.qml`
  - Theme-native triage inbox modal using `IconGlyph`, `ProtocolBadge`, and `i18n/{en,it,da}.json`.

### Shared contract with Topology (`Map`)
Only two clean integration points are shared with [topology-map.md](topology-map.md):
- The `deviceType` classifier (`classifyDiscoveredHost`).
- The workspace host creation path (`Backend::importDiscoveredHosts`).

---

## 7. Phased Delivery

| Phase | Scope |
| --- | --- |
| **Phase 1 — Discover MVP** | `DiscoverDialog` triage inbox, local subnet picker + custom CIDR + size guard, SSH/RDP/VNC/Web + console + custom + extended ports, ARP/OUI + PTR + SSH/VNC/RDP/Web fingerprinting, explainable `deviceType` scoring, New/Extra port/Saved/Hidden filters, Ignore list persisted in `state.json`, one-click multi-host Import into chosen group. |
| **Phase 2 — Smart Auto-scan** | Optional per-workspace passive ARP/mDNS/SSDP listeners, opt-in periodic active scan on local RFC1918 ≤ `/24`, subtle status badge when new devices appear, and optional local result cache under `~/.cache/uplink/`. |
