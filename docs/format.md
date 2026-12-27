# Uplink Workspace Format (`uplink.workspace/v2`)

Uplink stores each collection of hosts, groups, and credential definitions as a
plain, git-friendly, secret-free JSON file under:

```text
~/.config/uplink/workspaces/<slug>.json
```

You can also open, create, or move workspaces to dedicated **external files**
anywhere on disk (for example a Git repository, Syncthing/Nextcloud folder, or
SMB/NFS share) via the workspace picker (`Open workspace…`, `New workspace… →
External file…`, or `Properties… → Move to file…`) or `uplink workspaces
link|unlink`. When moving a local workspace to an external file via the save
dialog, confirming replacement updates the destination file in place (unless it
lives inside `~/.config/uplink/workspaces/` or is actively used by a different
workspace ID) without duplicating the link entry.
Personal per-machine state is persisted separately in
`~/.config/uplink/state.json` (`0600`):

- `activeWorkspaceId` and `connectionDefaults`
- `linkedWorkspaces` (`[{ "path": "...", "readOnly": false }]`)
- `workspaceStates.<workspaceId>`: `sidebarWidth`, `inspectorWidth`,
  `favorites`, `lastConnected`, and `localKeyringIds`

Legacy single-file v1 inventories (`~/.config/uplink/connections.json`) and
legacy `reach.workspace/v2` workspace files are still readable and migrate
automatically when saved.

## Design principles

1. **Zero secrets on disk:** passwords and passphrases are never written to
   JSON. On local workspace files `hasKeyringPassword: true` may be recorded for
   compatibility; on linked/shared and exported JSON files it is omitted so each
   machine tracks only its own keyring in `state.json` (`localKeyringIds`). The
   secret itself always lives in the OS keyring (`secret-tool` /
   `org.freedesktop.secrets`) keyed by `app=uplink, id=<uuid>`.
2. **Clean shared files:** personal fields (`favorite`, `lastConnected`,
   `sidebarWidth`, `inspectorWidth`) are kept in `state.json` and omitted from
   workspace files managed in multi-workspace mode, keeping Git diffs and sync
   folders clean. Linked files are watched via `QFileSystemWatcher` and checked
   against a SHA-256 hash before saving so external changes never get silently
   overwritten.
3. **Centralized credentials & inheritance:** reusable `credentials` entries
   are defined once per workspace and resolved for every host according to
   `credentialMode`:
   - `inherit` *(default)*: walks up the host's `group` hierarchy
     (`Cloud / Production` → `Cloud` → `workspace.defaultCredentialId`).
   - `linked`: uses the explicit `credentialId`.
   - `custom`: uses host-local `username`, `domain`, `keyFile`, and optional
     keyring secret.
   - `none`: passes no credential (prompt on connect).
4. **Device categories & group default icons:** hosts and groups accept an
   optional `deviceType` / `defaultDeviceType` (`server`, `pc`, `laptop`,
   `network`, `router`, `switch`, `firewall`, `ap`, `hypervisor`, `container`,
   `database`, `storage`, `printer`, `camera`, `ups`, `industrial`, `cloud`).
   When omitted, hosts inherit their group's `defaultDeviceType` (walking up
   parent groups) before falling back to a high-precision local heuristic.
5. **Environment separation via Workspaces:** each workspace carries an
   optional semantic color tag (`blue`, `green`, `orange`, `red`, `cyan`,
   `magenta`) to distinguish environments such as Production, Staging, Lab, or
   separate clients.
6. **Open interoperability:**
   - Primary format: `uplink.workspace/v2` JSON (validated against
     [`schemas/uplink-workspace.schema.json`](../schemas/uplink-workspace.schema.json)).
   - Standard SSH interop: import and export OpenSSH `~/.ssh/config` blocks
     (`Host`, `HostName`, `User`, `Port`, `IdentityFile`, `ProxyJump`).
   - Optional migration: unencrypted Royal TS `.rtsz` XML import (all embedded
     passwords, `RoyalCredential` blobs, and `AutoFillMapping` values are
     skipped automatically).

## Minimal example

```json
{
  "$schema": "https://raw.githubusercontent.com/gbordiga/uplink/master/schemas/uplink-workspace.schema.json",
  "schema": "uplink.workspace/v2",
  "workspace": {
    "id": "ws-homelab",
    "name": "Homelab",
    "color": "green",
    "defaultCredentialId": ""
  },
  "credentials": [
    {
      "id": "cred-ssh-ops",
      "name": "Ops SSH Key",
      "kind": "ssh-key",
      "username": "ops",
      "domain": "",
      "keyFile": "~/.ssh/id_ed25519",
      "notes": ""
    }
  ],
  "groups": [
    {
      "path": "Lab / Linux",
      "defaultCredentialId": "cred-ssh-ops",
      "defaultDeviceType": "server"
    }
  ],
  "hosts": [
    {
      "id": "host-pve-01",
      "name": "pve-01",
      "protocol": "ssh",
      "deviceType": "hypervisor",
      "group": "Lab / Linux",
      "host": "10.0.10.20",
      "port": 22,
      "credentialMode": "inherit",
      "credentialId": "",
      "useTls": true
    }
  ]
}
```
