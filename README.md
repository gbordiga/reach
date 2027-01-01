# Uplink

![Uplink remote access launcher](docs/screenshot.png)

A native remote access launcher for [Omarchy](https://omarchy.org), written in C++17 and Qt 6 Quick and inspired by Royal TS and Termius.

Built for sysadmins, IT consultants, developers, and homelabbers who want SSH, RDP, VNC, and Web consoles (such as Proxmox or ESXi) organized in one window instead of scattered across terminals, clients, and browser bookmarks.

## Install

On **Arch / Omarchy (`x86_64`)**, install the prebuilt package from the [latest GitHub Release](https://github.com/gbordiga/uplink/releases/latest):

```bash
curl -fL -o /tmp/uplink-remote-latest-x86_64.pkg.tar.zst https://github.com/gbordiga/uplink/releases/latest/download/uplink-remote-latest-x86_64.pkg.tar.zst
sudo pacman -U /tmp/uplink-remote-latest-x86_64.pkg.tar.zst
rm -f /tmp/uplink-remote-latest-x86_64.pkg.tar.zst
```

The Arch package is named `uplink-remote` (to avoid colliding with the unrelated `uplink` game on AUR) and replaces any legacy local `uplink` package automatically via `conflicts`/`replaces`. The executable (`/usr/bin/uplink`), desktop entry (`uplink.desktop`), icons, config paths, and Omarchy bar plugin ID remain unchanged.

To build from source instead, see [Build, test, and install](#build-test-and-install). Try sample workspaces without touching your config using `uplink --demo`.

## Features

- **Workspaces:** separate clients, sites, or environments into standalone, color-tagged workspaces under `~/.config/uplink/workspaces/<slug>.json`. The workspace picker groups your workspaces (showing `Local` or the shortened parent folder of each external file), active-workspace actions (`Properties…`, `Export…`, `Remove from list` / `Delete…`), and global actions (`New workspace…`, `Open workspace…`, `Import…`). Inside `New workspace` and `Workspace properties` you can choose **Local (Uplink)** or **External file…**, copy the file path, toggle read-only mode, or move a local workspace directly to an external JSON file (Git, Syncthing, Nextcloud, SMB/NFS) — with live reload, SHA-256 conflict detection, and personal state (`favorites`, `lastConnected`, column widths, and local keyring presence) kept strictly in `~/.config/uplink/state.json`.
- **Hierarchical groups & device categories:** organize hosts in nested, collapsible groups (`Cloud / Production`, `Lab / Linux`, …), toggle grouping between `Group` and `Protocol`, assign a default credential and default icon to any group, and classify hosts across 17 categories (`server`, `pc`, `laptop`, `network`, `router`, `switch`, `firewall`, `ap`, `hypervisor`, `container`, `database`, `storage`, `printer`, `camera`, `ups`, `industrial`, `cloud`) with high-precision auto-detection and icon-visible pickers.
- **Inherited credentials in your OS keyring:** define reusable identities (`password`, `ssh-key`, `user`) once per workspace or group and inherit them down the tree (`inherit`, `linked`, `custom`, or `none`). Secrets stay strictly in the OS keyring (`secret-tool` / `org.freedesktop.secrets`), never in JSON.
- **Four protocols in one place:**
  - **SSH** via `omarchy-launch-tui` (fallback `xdg-terminal-exec` / `foot`), keeping the terminal open on non-zero exit so errors stay readable
  - **RDP** via built-in Qt Quick viewer (`libfreerdp3`) with dynamic resolution (adapts to tiled or `F11`/`Super+F` fullscreen without grabbing compositor shortcuts), HiDPI scaling, auto-reconnect, bidirectional clipboard, optional audio, TOFU + changed-certificate verification, and keyring credentials
  - **VNC** via built-in Qt Quick viewer (`libvncserver` / `libvncclient`) with fit/1:1 scaling, view-only mode, clipboard sync, `Ctrl+Alt+Del`, and keyring password prompts
  - **Web** via `omarchy-launch-webapp` (fallback browser / `xdg-open`), with a single combined `URL` field (`https://host:port/path`) and an optional `--ignore-certificate-errors` isolated profile for self-signed consoles (Royal TS `RoyalVMwareConnection` imports as `web` `/ui/`)
- **Omarchy bar plugin:** launch favorite hosts from any workspace straight from the top bar — see [Omarchy Bar Plugin](#omarchy-bar-plugin).
- **On-demand TCP reachability checks:** parallel async probes with status dots, unreachable markers, and latency in tooltips. No background polling.
- **Clean import & export:** open, git-friendly JSON workspaces (`uplink.workspace/v2`), OpenSSH `~/.ssh/config` blocks, and optional unencrypted Royal TS `.rtsz` XML import that automatically strips embedded credentials, inline passwords, `AutoFillMapping` values, and secrets inside names.
- **Keyboard control & headless CLI:** clean two-column layout with inline hover actions (`Check`, `Edit`, `Favorite`, `⋮` / right-click menu), instant search alongside `New host` / `New credential`, icon-based filter and sort pickers (with `Clear filters` at the top), unified two-column dialogs (`Settings`, `New host`, `New credential`), `V` to switch between Hosts and Credentials, multi-step `Ctrl+Z` / `Ctrl+Shift+Z` undo/redo, and a `--json` CLI for scripting.
- **Live Omarchy integration:** follows your Omarchy theme (light or dark, with crisp dark modal scrims), Hyprland corner rounding, and desktop language (`en`, `it`, `da`, plus RTL mirroring) live, with a resizable sidebar that scales down cleanly to narrow splits.

## More views

![Uplink new host dialog](docs/new-host.png)

![Uplink centralized credentials](docs/credentials.png)

![Uplink settings dialog](docs/settings.png)

## Headless CLI

```bash
uplink [open] [--demo] [--workspace <name>] [--connect <id>] [<file>]
uplink workspaces list|create|remove|link|unlink [--color <c>] [--read-only] [--json]
uplink credentials list|add|remove [--workspace <name>] [--json]
uplink list [--workspace <name> | --all-workspaces] [--favorites] [--protocol ssh|rdp|vnc|web] [--type <type>] [--group <path>] [--search <text>] [--json]
uplink add --name <name> --protocol <proto> --host <host> [--port <n>] [--user <user>] [--domain <d>] [--group <g>] [--credential <id>] [--type auto|<type>] [--key <file>] [--extra-args <args>] [--notes <text>] [--favorite] [--ignore-cert] [--no-tls] [--workspace <name>] [--json]
uplink remove <id> [--workspace <name>] [--json]
uplink import <file> [--format auto|json|ssh|rtsz] [--workspace <name>] [--json]
uplink export <file> [--format json|ssh] [--workspace <name>] [--json]
uplink check [<id>] [--timeout <ms>] [--workspace <name> | --all-workspaces] [--favorites] [--json]
uplink --help | --version
```

Workspace-scoped commands also accept `--config <file>` to operate on a single workspace file directly.
Without a selector, these commands use the active workspace when available.
Use `uplink workspaces create <name>` before targeting a new managed workspace with `--workspace`.
Value options accept `--option=value` as well as `--option value`. Use `--` before a positional ID or path that starts with a dash.

## Build, test, and install

### Dependencies (Arch / Omarchy)

- Build: `base-devel`, `cmake`, `pkgconf`, `qt6-base`, `qt6-declarative`, `qt6-svg`, `qt6-wayland`, `libvncserver`, `freerdp`
- Runtime (included in Omarchy base + Uplink): `freerdp` (`libfreerdp3` built-in RDP), `libvncserver` (`libvncclient` built-in VNC), `openssh` (SSH), `libsecret` (`secret-tool` keyring), `xdg-desktop-portal`
- Optional protocol clients: `chromium` (Web)

### Commands

```bash
./bin/build
./bin/test -V
cmake --install build --prefix ~/.local
```

Run `uplink --demo` to explore sample workspaces, groups, and credentials without touching your config.

## Omarchy Bar Plugin

![Uplink bar plugin](share/omarchy-plugin/io.github.gbordiga.uplink-panel/preview.png)

Uplink ships a matching Omarchy bar widget (`io.github.gbordiga.uplink-panel`) under `share/omarchy-plugin/io.github.gbordiga.uplink-panel/` and installs it to `/usr/share/uplink/omarchy-plugin/io.github.gbordiga.uplink-panel` (or `~/.local/share/uplink/omarchy-plugin/io.github.gbordiga.uplink-panel`).

The widget is opt-in so installs and package upgrades never touch your personal `~/.config/omarchy/` layout.

### Enable from Uplink Settings (recommended)

Open **Settings → General → Omarchy bar widget** and toggle **Show favorites in the Omarchy bar**. Uplink automatically links the plugin bundle, enables it in Omarchy, shows live status, and lets you choose the bar position (**Left**, **Center**, or **Right**).

### Manual CLI setup

```bash
# Use ~/.local/share/... for local installs or /usr/share/... for system packages
ln -sfn ~/.local/share/uplink/omarchy-plugin/io.github.gbordiga.uplink-panel ~/.config/omarchy/plugins/io.github.gbordiga.uplink-panel
omarchy plugin enable io.github.gbordiga.uplink-panel --section right
```

It reads favorites across all workspaces via `uplink list --all-workspaces --favorites --json` and launches them through `uplink open --workspace <slug> --connect <id>` (reusing Uplink's credential inheritance, OS keyring integration, and built-in RDP/VNC viewers).

## Notes on format, packaging & CI

- Workspace files follow `uplink.workspace/v2`, validated by [`schemas/uplink-workspace.schema.json`](schemas/uplink-workspace.schema.json) — see [`docs/format.md`](docs/format.md). Legacy v1 `connections.json` and `reach.workspace/v2` files migrate automatically. JSON exports and shared workspace files omit `hasKeyringPassword` and personal fields (`favorite`, `lastConnected`, column widths).
- Import/export dialogs use native `xdg-desktop-portal` (`org.freedesktop.portal.FileChooser`).
- `.github/workflows/test.yml` reads dependencies from `omacom/omarchy-pkgs` once `pkgbuilds/uplink-remote/PKGBUILD` lands there and falls back to Uplink's Arch dependency list until then so CI runs cleanly on every push.

## License

MIT — see [LICENSE](LICENSE). Portal file chooser (`src/filepicker.h`, `src/portalfilepicker.{h,cpp}`) and Omarchy app template files (`src/theme.{h,cpp}`, `src/translator.{h,cpp}`, `bin/build`, `bin/test`, `.github/workflows/test.yml`) are adapted from [omacom/omacut](https://github.com/omacom/omacut) and the Omarchy app templates (MIT, David Heinemeier Hansson).
