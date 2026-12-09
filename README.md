# Puck Bridge — Omarchy Companion & LAN Bridge

![Puck Omarchy Companion](docs/screenshot.png)

Native C++17 / Qt 6 Quick companion app and authenticated LAN HTTP bridge connecting your **Omarchy** (Hyprland) Linux desktops to **[Puck OS](https://github.com/marcho78/puckos)** on the Waveshare ESP32-S3-Touch-AMOLED-1.75C.

## Features

- **Single compiled binary** — built the Omarchy way (C++17 + Qt 6 Quick + CMake), zero Python or Node runtime required.
- **Native Omarchy look & feel** — follows your active Omarchy theme palette, Hyprland window rounding, and desktop language live, with Material 3 / macOS Settings styling and keyboard-first controls.
- **Dynamic app discovery & live icons** — indexes every XDG `.desktop` app, TUI, Flatpak, and Omarchy web app (`QFileSystemWatcher`, zero polling), rasterizes PNG/SVG app icons on the fly to `LVGL RGB565A8` (`GET /apps/icon`) for the Puck's **Omarchy Shortcuts** launcher, and focuses existing Hyprland windows before launching duplicates.
- **App Profiles, Hotkeys & `SKILL.md` Capabilities** — organize per-app keyboard shortcuts (`wtype`) and attach app `SKILL.md` files so SI Puck voice can inspect and run allowlisted app CLI commands safely.
- **Zero-config LAN auto-discovery** — broadcasts a lightweight UDP beacon on port `8766` so Puck OS detects your machines automatically in **Puck Console → System → Devices**.
- **GUI + Headless systemd service** — run from the Omarchy app launcher (`Super + Space` → `Puck`) or continuously in the background via `puck serve` (`puck.service`).

---

## Prerequisites

On Arch / Omarchy Linux:

```bash
sudo pacman -S --needed cmake ninja qt6-base qt6-declarative qt6-svg wtype wl-clipboard
```

Optional (already included on Omarchy): `hyprland` (`hyprctl`), `libnotify` (`notify-send`), `wireplumber` (`wpctl`), `playerctl`, `gtk3` (`gtk-launch`).

---

## Install

### One-Command Install (Recommended)

```bash
git clone https://github.com/marcho78/puck-bridge.git
cd puck-bridge
./bin/install
```

This builds the binary, runs the full unit test suite, installs `puck` + desktop entry + icon into `~/.local`, installs and enables the `systemd --user` background service (`puck.service`), and verifies `http://127.0.0.1:8765/health`.

### Manual Build & Install

```bash
./bin/build
./bin/test -V
cmake --install build --prefix ~/.local
install -Dm644 share/puck.service ~/.config/systemd/user/puck.service
systemctl --user daemon-reload
systemctl --user enable --now puck.service
```

### Allow Port `8765` on Your LAN Firewall (UFW)

If UFW is enabled, allow your local subnet once (or click **Copy UFW** in **Puck → Connection**):

```bash
sudo ufw allow from 192.168.0.0/16 to any port 8765 proto tcp comment 'Puck OS bridge'
```

*(The outbound UDP discovery beacon on port `8766` requires no inbound firewall rule.)*

---

## Pairing Machines with Puck OS

You can pair **up to 6 Omarchy PCs** with one Puck (e.g., laptop + desktop + workstation) and switch between them by voice or in the Puck's **Omarchy Shortcuts** app.

1. **Install & start Puck** on each Omarchy PC (`./bin/install`).
   - On first run, Puck creates `~/.config/puck/config.json` with owner-only (`0600`) permissions and generates a random 32-character `X-Puck-Key` secret.
2. **Open Puck** (`Super + Space` → `Puck`) → **Connection** tab:
   - Optionally click **Rename** to give this PC a friendly spoken name (e.g., `Laptop`, `Desktop`, `Workstation`).
   - Click **Copy Secret** (and **Copy URL** if pairing manually).
3. **Open Puck Console** in your browser (`http://<puck-ip>/` — find the Puck's IP in the **Console** app on the Puck).
4. Go to **System → Devices**:
   - Your running Omarchy PCs appear automatically under **Discovered on LAN** within 4 seconds.
   - Click **Pair** next to the machine (or **+ Add Machine** manually), paste the **Bridge Secret**, and click **Save**.
   - Click **Test** to verify end-to-end connectivity from the Puck.
5. Repeat on any additional PCs and star your preferred **Default** machine.

### Using Paired Machines
- **Visual Launcher (on Puck):** Open **Omarchy Shortcuts** on the Puck home screen → tap any app icon to open/focus it, or tap the top machine pill (`● Laptop ▾`) to switch PCs.
- **Voice Control (SI Puck):** Say *"Open Chromium on workspace 2"*, *"Move Herdr to workspace 3"*, *"Switch to Desktop and open Terminal"*, *"Mute my mic"*, *"Toggle nightlight"*, or *"Set theme to Tokyo Night"*.

---

## Apps, Shortcuts & `SKILL.md` Capabilities

Open **Puck → Apps & Skills**:

- **New Shortcut (`N`):** Create either a **Keyboard Hotkey** (e.g. `Ctrl + T` scoped to Chromium) or a **Direct Command** (explicit `argv` array, no shell).
- **Attach Skill (`K`):** Auto-detects `SKILL.md` files in `~/.agents/skills`, `~/.gemini/config/skills`, `~/.claude/skills`, `~/.codex/skills`, `/usr/share/omarchy/default/agents/skills`, and `~/.config/omarchy/plugins/*/skills/`.
  - For CLI apps that embed their skill via `--skill` (such as `herdr-app`), export it once:
    ```bash
    mkdir -p ~/.agents/skills/herdr-app
    herdr-app --skill > ~/.agents/skills/herdr-app/SKILL.md
    ```
  - Click any attached skill's **Inspect / Edit** button to review its allowlisted command prefixes, test commands, or pin commands as shortcuts.

---

## Updating

```bash
./bin/update
```

Pulls latest changes (if tracking a git remote), rebuilds, runs all unit tests, reinstalls into `~/.local`, and restarts `puck.service` without touching `~/.config/puck/config.json`.

---

## Uninstalling

Remove the binary, launcher entry, icon, and systemd service (keeps `~/.config/puck/config.json` in case you reinstall):

```bash
./bin/uninstall
```

Remove everything **including** your saved `~/.config/puck/config.json` secret, shortcuts, and skills:

```bash
./bin/uninstall --purge
```

Optional: remove the UFW rule if you added one (`sudo ufw status numbered` → `sudo ufw delete <num>`).

---

## Keyboard Shortcuts

| Key | Action |
|-----|--------|
| `1` / `2` / `3` | Switch between **Activity**, **Apps & Skills**, and **Connection** |
| `N` | New Shortcut |
| `K` | Attach App Skill (`SKILL.md`) |
| `U` | Copy Bridge URL |
| `C` | Copy Bridge Secret |
| `R` | Rotate Bridge Secret |
| `E` | Rename Machine |
| `Ctrl + Shift + S` | Start / Stop bridge |
| `Ctrl + R` | Restart bridge service |
| `?` | Toggle shortcuts help overlay |
| `Q` | Quit GUI (background `puck.service` keeps running) |

---

## Troubleshooting & Logs

- **Live bridge logs:**
  ```bash
  journalctl --user -u puck.service -f
  ```
- **Check bridge health:**
  ```bash
  curl -s http://127.0.0.1:8765/health
  ```
- **Restart background bridge:**
  ```bash
  systemctl --user restart puck.service
  ```
- **Puck cannot reach PC:** Verify both devices are on the same LAN subnet, UFW allows TCP `8765`, and `allowed_cidrs` in `~/.config/puck/config.json` includes your Puck's subnet.

---

## Documentation

- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — Architecture, `config.json` schema, HTTP API, actions, icon serving, and `SKILL.md` catalog
- [SECURITY.md](SECURITY.md) — Security model, secret handling, and vulnerability reporting
- [CONTRIBUTING.md](CONTRIBUTING.md) — Building, testing, i18n rules, and contributing
- [LICENSE](LICENSE) — MIT License
