# Puck

![Puck Omarchy Companion](docs/screenshot.png)

Native C++ / Qt Quick companion and authenticated LAN bridge for controlling your **Omarchy** Linux desktop from **Puck OS**.

- **Single compiled binary** — built the Omarchy way (C++17 + Qt 6 Quick + CMake), zero Python or external runtime dependencies.
- **Native Omarchy experience** — follows your Omarchy theme palette, Hyprland window rounding, and desktop language live, with RTL mirroring and keyboard-first controls.
- **Zero-hardcoding app discovery** — dynamically indexes installed XDG `.desktop` apps, TUIs, and Omarchy web apps (auto-refreshing via `QFileSystemWatcher`), focusing existing windows in Hyprland before launching duplicates.
- **Event-driven** — listens directly to Hyprland's UNIX event socket for live workspace and active-window tracking (zero polling).
- **GUI + Headless modes** — launch from the Omarchy app launcher (`Super + Space` → `Puck`) or run headlessly with `puck serve`.

## Quick Start

### 1. Build & Install Locally

```bash
./bin/build
./bin/test -V
cmake --install build --prefix ~/.local
```

This installs `~/.local/bin/puck`, `~/.local/share/applications/puck.desktop`, and `~/.local/share/icons/hicolor/scalable/apps/puck.svg` so **Puck** appears in the Omarchy app launcher (`Super + Space`).

### 2. Allow Port `8765` on Your LAN (UFW)

If UFW is enabled on Omarchy, run once (or click **Copy UFW** inside the Puck app):

```bash
sudo ufw allow from 192.168.0.0/16 to any port 8765 proto tcp comment 'Puck OS bridge'
```

### 3. Pair with Puck OS

1. Open **Puck** (`Super + Space` → `Puck`). On first run it creates `~/.config/puck/config.json` (`0600`) with a random 32-character URL-safe secret and starts listening on `:8765`.
2. Open **Puck Console** in your browser → **SI Puck → Device Audio & Bridge**.
3. Click **Copy URL** and **Copy Secret** in the Puck app, paste them into Puck Console, and click **Save**.
4. Talk to SI Puck: *"Switch to workspace 2"*, *"Open Obsidian"*, *"Mute my mic"*, *"Toggle nightlight"*, *"What music apps do I have?"*, or *"Lock my PC"*.

## Headless Mode

The same binary runs without a display (useful for `systemd --user` autostart or SSH sessions):

```bash
puck serve
```

## Keyboard Shortcuts

| Key | Action |
|-----|--------|
| `Space` | Start or stop the bridge |
| `U` | Copy bridge URL |
| `C` | Copy bridge secret |
| `R` | Rotate bridge secret |
| `N` | Add a custom allowlisted shortcut |
| `1` / `2` | Switch between Activity and Shortcuts |
| `?` | Show or hide the shortcuts overlay |
| `Q` | Quit |

## Documentation

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the complete architecture, `~/.config/puck/config.json` schema, HTTP endpoints, full action reference, dynamic XDG app discovery, and security model.
