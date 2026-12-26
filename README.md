# Reach

![Reach remote access launcher](docs/screenshot.png)

A minimal, keyboard-first remote access launcher built natively for [Omarchy](https://omarchy.org) with C++17 and Qt 6 Quick — inspired by Royal TS and Termius, without Electron or bloated vaults.

Reach organizes **Workspaces** of SSH, RDP, VNC, and Web consoles (including hypervisors such as ESXi/Proxmox) with **centralized, inheritable credentials** stored cleanly in your OS keyring, in one sharp window that follows your Omarchy theme (light or dark), Hyprland corner rounding, and desktop language live (`en`, `it`, `da`, plus RTL mirroring).

![Reach centralized credentials](docs/credentials.png)

## Features

- **Multi-workspace organization:** keep clients, sites, or environments separated in standalone, color-tagged workspaces under `~/.config/reach/workspaces/<slug>.json`.
- **Open standard file format (`reach.workspace/v2`):** git-friendly JSON validated by [`schemas/reach-workspace.schema.json`](schemas/reach-workspace.schema.json) — see [`docs/format.md`](docs/format.md). Legacy v1 `connections.json` migrates automatically.
- **Centralized credentials & inheritance:** define reusable identities (`password`, `ssh-key`, `user`) once per workspace and resolve them per host via `inherit` (group hierarchy → workspace default), `linked`, `custom`, or `none`. Secrets stay strictly in your OS keyring (`secret-tool` / `org.freedesktop.secrets`), never in JSON.
- **Open interoperability + optional Royal TS import:** import/export Reach Workspace JSON and standard OpenSSH `~/.ssh/config` blocks. Unencrypted Royal TS `.rtsz` XML import is available as an optional migration option and automatically strips embedded credentials, inline passwords, `AutoFillMapping` values, and secrets inside names.
- **Four protocols, native launchers:**
  - **SSH** via `omarchy-launch-tui` (fallback `xdg-terminal-exec` / `foot`), keeping the terminal open on non-zero exit so auth or host errors stay readable
  - **RDP** via built-in native Qt Quick viewer powered by `libfreerdp3`, with Display Control dynamic resolution (adapting automatically to tiled or `F11`/`Super+F` fullscreen layouts without grabbing compositor shortcuts), bidirectional clipboard, optional audio playback, TOFU + changed-certificate verification, and OS keyring credentials
  - **VNC** via built-in native Qt Quick viewer powered by `libvncserver` (`libvncclient`), with fit/1:1 scaling, view-only toggle, clipboard sync, `Ctrl+Alt+Del`, and OS keyring password prompts
  - **Web** via `omarchy-launch-webapp` (fallback browser / `xdg-open`), with optional `--ignore-certificate-errors` isolated profile for self-signed consoles (Royal TS `RoyalVMwareConnection` imports cleanly as `web` `/ui/`)
- **On-demand TCP reachability checks:** asynchronous parallel probes with millisecond latency badges and symbol tags for unreachable hosts. No background polling.
- **Responsive layout with accordion grouping:** sort by `Group` or `Protocol` to fold/unfold collapsible sections cleanly, resize either side column via draggable dividers (saved per workspace; double-click to reset), and shrink down smoothly to compact split widths.
- **Full keyboard workflow & undo/redo:** instant search, collapsible group tree, single-key navigation, protocol filters (`1`–`5`), `V` toggle between Hosts and Credentials, and multi-step `Ctrl+Z` / `Ctrl+Shift+Z` undo/redo.
- **Native desktop dialogs:** Import/Export use `xdg-desktop-portal` (`org.freedesktop.portal.FileChooser`).
- **Headless CLI:** JSON-capable workspace, credential, import/export, and reachability commands with no display required.

## Keyboard shortcuts

| Keys | Action |
| --- | --- |
| `Return` / `Space` | Connect to selected host |
| `↑` / `↓` or `J` / `K` | Move selection |
| `V` | Switch between **Hosts** and **Credentials** views |
| `/` or `Ctrl+F` | Focus search |
| `N` or `Ctrl+N` | New host or credential |
| `E` or `Ctrl+E` | Edit selected item |
| `I` or `Ctrl+I` | Open Import chooser (JSON, OpenSSH config, optional `.rtsz`) |
| `Ctrl+Shift+E` | Open Export chooser (JSON or OpenSSH config) |
| `P` / `Shift+P` | Check selected / visible hosts |
| `F` | Toggle favorite |
| `C` | Copy target URL or `ssh` command |
| `D` | Duplicate selected item |
| `Delete` | Delete selected item (with usage warning for credentials) |
| `1` – `5` | Filter protocol (`All`, `SSH`, `RDP`, `VNC`, `Web`) |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / Redo |
| `Ctrl+,` | Open settings (standard connection defaults) |
| `?` or `F1` | Show or hide keyboard shortcuts |
| `Escape` | Close popup/dialog or clear search |
| `Q` or `Ctrl+Q` | Quit |

Single-key shortcuts pause automatically while typing in any search field or dialog.

## Headless CLI

```bash
reach workspaces list|create|remove [--color <c>] [--json]
reach credentials list|add|remove [--workspace <name>] [--json]
reach list [--workspace <name>] [--protocol ssh|rdp|vnc|web] [--group <path>] [--search <text>] [--json]
reach add --name <name> --protocol <proto> --host <host> [--port <n>] [--user <user>] [--domain <d>] [--group <g>] [--credential <id>] [--workspace <name>] [--json]
reach remove <id> [--workspace <name>] [--json]
reach import <file> [--format auto|json|ssh|rtsz] [--workspace <name>] [--json]
reach export <file> [--format json|ssh] [--workspace <name>] [--json]
reach check [<id>] [--timeout <ms>] [--workspace <name>] [--json]
reach --help | --version
```

All commands also accept `--config <file>` to operate on a single workspace file directly.

## Build, test, and install

### Dependencies (Arch / Omarchy)

- Build: `base-devel`, `cmake`, `pkgconf`, `qt6-base`, `qt6-declarative`, `qt6-svg`, `qt6-wayland`, `libvncserver`, `freerdp`
- Runtime (included in Omarchy base + Reach): `freerdp` (`libfreerdp3` built-in RDP), `libvncserver` (`libvncclient` built-in VNC), `openssh` (SSH), `libsecret` (`secret-tool` keyring), `xdg-desktop-portal`
- Optional protocol clients: `chromium` (Web)

### Commands

```bash
./bin/build
./bin/test -V
cmake --install build --prefix ~/.local
```

Run `reach --demo` to explore sample workspaces, groups, and credentials without touching your config.

## Omarchy Bar Plugin

Reach ships a matching Omarchy bar widget (`io.github.gbordiga.reach-panel`) under `share/omarchy-plugin/io.github.gbordiga.reach-panel/` and installs it to `/usr/share/reach/omarchy-plugin/io.github.gbordiga.reach-panel` (or `~/.local/share/reach/omarchy-plugin/io.github.gbordiga.reach-panel`).

Link and enable it on the bar:

```bash
ln -sfn /usr/share/reach/omarchy-plugin/io.github.gbordiga.reach-panel ~/.config/omarchy/plugins/io.github.gbordiga.reach-panel
omarchy plugin enable io.github.gbordiga.reach-panel
omarchy bar put io.github.gbordiga.reach-panel --section right
```

It reads favorites across all workspaces via `reach list --all-workspaces --favorites --json` and launches them through `reach open --workspace <slug> --connect <id>` (reusing Reach's credential inheritance, OS keyring integration, and built-in RDP/VNC viewers).

## Notes on packaging & CI

`.github/workflows/test.yml` reads dependencies from `omacom/omarchy-pkgs` once `pkgbuilds/reach/PKGBUILD` lands there and falls back to Reach's Arch dependency list until then so CI runs cleanly on every push.

## License

MIT — see [LICENSE](LICENSE). Portal file chooser (`src/filepicker.h`, `src/portalfilepicker.{h,cpp}`) and Omarchy app template files (`src/theme.{h,cpp}`, `src/translator.{h,cpp}`, `bin/build`, `bin/test`, `.github/workflows/test.yml`) are adapted from [omacom/omacut](https://github.com/omacom/omacut) and the Omarchy app templates (MIT, David Heinemeier Hansson).
