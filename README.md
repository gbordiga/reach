# Reach

![Reach remote access launcher](docs/screenshot.png)

A minimal, keyboard-first remote access launcher built natively for [Omarchy](https://omarchy.org) with C++17 and Qt 6 Quick — inspired by Royal TS, without Electron or bloated vaults.

Reach manages SSH, RDP, VNC, Web consoles, and VMware/hypervisor links in one sharp window that follows your Omarchy theme (light or dark), Hyprland corner rounding, and desktop language live (`en`, `it`, `da`, plus RTL mirroring).

## Features

- **Five protocols, native launchers:** launches SSH in your terminal, RDP via FreeRDP 3 (`sdl-freerdp3` / `xfreerdp3`), VNC via TigerVNC/gvncviewer/Remmina, and Web / VMware consoles as Chromium web apps (`omarchy-launch-webapp`).
- **Safe by default:** connections live in `~/.config/reach/connections.json` with **zero passwords on disk**. Optional RDP passwords are stored in the system keyring via `secret-tool` (`org.freedesktop.secrets`) and piped to FreeRDP over an anonymous stdin pipe (`/from-stdin:force`) — never passed on argv or through temp files.
- **Royal TS `.rtsz` XML importer:** imports folders and SSH/RDP/Web/VMware entries from unencrypted `.rtsz` XML documents while automatically skipping `RoyalCredential` objects, inline passwords, hardcoded `AutoFillMapping` values, and secrets embedded in object names.
- **On-demand TCP reachability checks:** probes selected or visible hosts asynchronously with latency readouts (`ms`). No background polling.
- **Native desktop dialogs:** Import/Export use `xdg-desktop-portal` (`org.freedesktop.portal.FileChooser`).
- **Full keyboard workflow & undo/redo:** instant search, single-key navigation, protocol filters (`1`–`6`), favorites, copy target/SSH command, and multi-step `Ctrl+Z` / `Ctrl+Shift+Z` undo/redo.
- **Headless CLI:** JSON-capable commands (`list`, `add`, `remove`, `import`, `export`, `check`) that run with no display server.

## Protocol launchers

| Protocol | Launcher order | Notes |
| --- | --- | --- |
| `ssh` | `omarchy-launch-tui` → `xdg-terminal-exec` → `foot` | Runs `ssh` with optional port, `-i` key file, and extra args |
| `rdp` | `sdl-freerdp3` → `xfreerdp3` → `wlfreerdp3` → `xfreerdp` | `/cert:tofu` default (toggleable), `+dynamic-resolution`, `/clipboard`, optional `/sound`, `/f`, stdin password |
| `vnc` | `vncviewer` → `xtigervncviewer` → `gvncviewer` → `remmina` | Reports a clear error if no VNC viewer is installed |
| `web` | `omarchy-launch-webapp` → `omarchy-launch-browser` → `xdg-open` | Defaults bare hosts to `https://` |
| `vmware` | `omarchy-launch-webapp` → `omarchy-launch-browser` → `xdg-open` | Opens `https://<host>[:port]/ui/` |

## Keyboard shortcuts

| Keys | Action |
| --- | --- |
| `Return` / `Space` | Connect to selected host |
| `↑` / `↓` or `J` / `K` | Move selection |
| `/` or `Ctrl+F` | Focus search |
| `N` or `Ctrl+N` | New connection |
| `E` or `Ctrl+E` | Edit selected connection |
| `I` or `Ctrl+I` | Import `.rtsz` or `.json` |
| `P` / `Shift+P` | Check selected / visible hosts |
| `F` | Toggle favorite |
| `C` | Copy target URL or `ssh` command |
| `D` | Duplicate connection |
| `Delete` | Delete connection (with confirmation) |
| `1` – `6` | Filter protocol (`All`, `SSH`, `RDP`, `VNC`, `Web`, `VMware`) |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / Redo |
| `?` or `F1` | Show or hide keyboard shortcuts |
| `Escape` | Close dialog or clear search |
| `Q` or `Ctrl+Q` | Quit |

Single-key shortcuts pause automatically while typing in the search box or any dialog.

## Headless CLI

```bash
reach list [--protocol ssh|rdp|vnc|web|vmware] [--group <name>] [--search <text>] [--json]
reach add --name <name> --protocol <proto> --host <host> [--port <n>] [--user <user>] [--domain <d>] [--group <g>] [--json]
reach remove <id> [--json]
reach import <file.rtsz|.json> [--json]
reach export <file.json> [--json]
reach check [<id>] [--timeout <ms>] [--json]
reach --help | --version
```

All commands accept `--config <file>` to target an alternate JSON store.

## Build, test, and install

### Dependencies (Arch / Omarchy)

- Build: `base-devel`, `cmake`, `qt6-base`, `qt6-declarative`, `qt6-svg`
- Optional runtime: `freerdp` (RDP), `openssh` (SSH), `libsecret` (keyring via `secret-tool`), `tigervnc` or `remmina` (VNC), `xdg-desktop-portal` (native dialogs)

### Commands

```bash
./bin/build
./bin/test -V
cmake --install build --prefix ~/.local
```

Run `reach --demo` to preview the interface with sample entries without touching your config.

## Notes on packaging & CI

`.github/workflows/test.yml` uses the shared Omarchy app workflow, which pulls dependencies from `omacom/omarchy-pkgs`. Until a package recipe is submitted there, run `./bin/test` locally to execute the full test suite (unit tests, `.rtsz` secret-stripping tests, command builder tests, TCP probe tests, CLI tests, catalog checks, and offscreen QML window tests).

## License

MIT — see [LICENSE](LICENSE). Portal file chooser (`src/filepicker.h`, `src/portalfilepicker.{h,cpp}`) and Omarchy app template files (`src/theme.{h,cpp}`, `src/translator.{h,cpp}`, `bin/build`, `bin/test`, `.github/workflows/test.yml`) are adapted from [omacom/omacut](https://github.com/omacom/omacut) and the Omarchy app templates (MIT, David Heinemeier Hansson).
