# Uplink Workspace Format (`uplink.workspace/v2`)

Uplink stores each collection of hosts, groups, and credential definitions as a
plain, git-friendly, secret-free JSON file under:

```text
~/.config/uplink/workspaces/<slug>.json
```

Active UI selection is persisted separately in `~/.config/uplink/state.json`.
Legacy single-file v1 inventories (`~/.config/uplink/connections.json`) and
legacy `reach.workspace/v2` workspace files are still readable and migrate
automatically when saved.

## Design principles

1. **Zero secrets on disk:** passwords and passphrases are never written to
   JSON. Only `hasKeyringPassword: true` is recorded; the secret itself lives
   in the OS keyring (`secret-tool` / `org.freedesktop.secrets`) keyed by
   `app=uplink, id=<uuid>`.
2. **Centralized credentials & inheritance:** reusable `credentials` entries
   are defined once per workspace and resolved for every host according to
   `credentialMode`:
   - `inherit` *(default)*: walks up the host's `group` hierarchy
     (`Cloud / Production` → `Cloud` → `workspace.defaultCredentialId`).
   - `linked`: uses the explicit `credentialId`.
   - `custom`: uses host-local `username`, `domain`, `keyFile`, and optional
     keyring secret.
   - `none`: passes no credential (prompt on connect).
3. **Environment separation via Workspaces:** each workspace carries an
   optional semantic color tag (`blue`, `green`, `orange`, `red`, `cyan`,
   `magenta`) to distinguish environments such as Production, Staging, Lab, or
   separate clients.
4. **Open interoperability:**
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
      "hasKeyringPassword": false,
      "notes": ""
    }
  ],
  "groups": [
    {
      "path": "Lab / Linux",
      "defaultCredentialId": "cred-ssh-ops"
    }
  ],
  "hosts": [
    {
      "id": "host-pve-01",
      "name": "pve-01",
      "protocol": "ssh",
      "group": "Lab / Linux",
      "host": "10.0.10.20",
      "port": 22,
      "credentialMode": "inherit",
      "credentialId": "",
      "useTls": true,
      "favorite": true
    }
  ]
}
```
