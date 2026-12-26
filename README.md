# Uplink

![Uplink remote access launcher](docs/screenshot.png)

A native remote access launcher for [Omarchy](https://omarchy.org), written in C++17 and Qt 6 Quick and inspired by Royal TS and Termius.

Uplink organizes **Workspaces** of SSH, RDP, VNC, and Web consoles (such as ESXi or Proxmox) with **centralized, inheritable credentials** stored in the OS keyring. Everything can be driven from the keyboard, and the window follows your Omarchy theme (light or dark), Hyprland corner rounding, and desktop language (`en`, `it`, `da`, plus RTL mirroring) live.

![Uplink centralized credentials](docs/credentials.png)

![Uplink settings dialog](docs/settings.png)

## Features

- **Workspaces:** separate clients, sites, or environments into color-tagged JSON files under `~/.config/uplink/workspaces/<slug>.json`.
- **Open file format (`uplink.workspace/v2`):** git-friendly JSON validated by [`schemas/uplink-workspace.schema.json`](schemas/uplink-workspace.schema.json) (see [`docs/format.md`](docs/format.md)). Legacy v1 `connections.json` and `reach.workspace/v2` files migrate automatically.
- **Centralized credentials & inheritance:** define reusable identities (`password`, `ssh-key`, `user`) once per workspace and resolve them per host via `inherit` (group hierarchy → workspace default), `linked`, `custom`, or `none`. Secrets stay in the OS keyring (`secret-tool` / `org.freedesktop.secrets`), never in JSON.
- **Import & export:** open JSON workspaces and OpenSSH `~/.ssh/config` blocks. Optional unencrypted Royal TS `.rtsz` XML import strips embedded credentials, inline passwords, `AutoFillMapping` values, and secrets inside names.
- **Four protocols:**
  - **SSH** via `omarchy-launch-tui` (fallback `xdg-terminal-exec` / `foot`), keeping the terminal open on non-zero exit so errors remain readable
  - **RDP** via built-in Qt Quick viewer (`libfreerdp3`) with dynamic resolution (adapts to tiled or `F11`/`Super+F` fullscreen without grabbing compositor shortcuts), HiDPI scaling, bidirectional clipboard, optional audio playback, TOFU + changed-certificate checks, and keyring credentials
  - **VNC** via built-in Qt Quick viewer (`libvncserver` / `libvncclient`) with fit/1:1 scaling, view-only mode, clipboard sync, `Ctrl+Alt+Del`, and keyring password prompts
  - **Web** via `omarchy-launch-webapp` (fallback browser / `xdg-open`), with optional `--ignore-certificate-errors` isolated profile for self-signed consoles (Royal TS `RoyalVMwareConnection` imports as `web` `/ui/`)
- **On-demand TCP reachability checks:** parallel async probes with latency badges and unreachable markers. No background polling.
- **Responsive layout & grouping:** group by `Group` or `Protocol` with collapsible sections, resize side columns via draggable dividers (saved per workspace; double-click to reset), and scale down cleanly to narrow splits.
- **Full keyboard control & undo/redo:** instant search, collapsible group tree, single-key navigation, protocol filters (`1`–`5`), `V` to toggle Hosts and Credentials, and multi-step `Ctrl+Z` / `Ctrl+Shift+Z` undo/redo.
- **Native dialogs & headless CLI:** file pickers use `xdg-desktop-portal` (`org.freedesktop.portal.FileChooser`); workspaces, hosts, credentials, import/export, and reachability checks are also scriptable via CLI with `--json`.

## Headless CLI

```bash
uplink [open] [--demo] [--workspace <name>] [--connect <id>] [<file>]
uplink workspaces list|create|remove [--color <c>] [--json]
uplink credentials list|add|remove [--workspace <name>] [--json]
uplink list [--workspace <name> | --all-workspaces] [--favorites] [--protocol ssh|rdp|vnc|web] [--group <path>] [--search <text>] [--json]
uplink add --name <name> --protocol <proto> --host <host> [--port <n>] [--user <user>] [--domain <d>] [--group <g>] [--credential <id>] [--workspace <name>] [--json]
uplink remove <id> [--workspace <name>] [--json]
uplink import <file> [--format auto|json|ssh|rtsz] [--workspace <name>] [--json]
uplink export <file> [--format json|ssh] [--workspace <name>] [--json]
uplink check [<id>] [--timeout <ms>] [--workspace <name> | --all-workspaces] [--favorites] [--json]
uplink --help | --version
```

Workspace-scoped commands also accept `--config <file>` to operate on a single workspace file directly.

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

Link and enable it on the bar:

```bash
ln -sfn /usr/share/uplink/omarchy-plugin/io.github.gbordiga.uplink-panel ~/.config/omarchy/plugins/io.github.gbordiga.uplink-panel
omarchy plugin enable io.github.gbordiga.uplink-panel
omarchy bar put io.github.gbordiga.uplink-panel --section right
```

It reads favorites across all workspaces via `uplink list --all-workspaces --favorites --json` and launches them through `uplink open --workspace <slug> --connect <id>` (reusing Uplink's credential inheritance, OS keyring integration, and built-in RDP/VNC viewers).

## Notes on packaging & CI

`.github/workflows/test.yml` reads dependencies from `omacom/omarchy-pkgs` once `pkgbuilds/uplink/PKGBUILD` lands there and falls back to Uplink's Arch dependency list until then so CI runs cleanly on every push.

## License

MIT — see [LICENSE](LICENSE). Portal file chooser (`src/filepicker.h`, `src/portalfilepicker.{h,cpp}`) and Omarchy app template files (`src/theme.{h,cpp}`, `src/translator.{h,cpp}`, `bin/build`, `bin/test`, `.github/workflows/test.yml`) are adapted from [omacom/omacut](https://github.com/omacom/omacut) and the Omarchy app templates (MIT, David Heinemeier Hansson).
