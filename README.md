# Puck

Native C++ / Qt Quick companion and LAN bridge for controlling your **Omarchy** desktop from **Puck OS**.

- Single compiled binary (no Python, no separate daemon required)
- Live Omarchy theme, Hyprland window rounding, and 50-language i18n
- Built-in authenticated HTTP/1.1 bridge (`QTcpServer`) compatible with Puck OS's `run_omarchy_action` voice tool
- Event-driven Hyprland workspace & active-window tracking (zero polling) with context-aware `/deck` tiles
- Supports both GUI mode (`puck`) and headless background mode (`puck serve`)

## Build & Test

```bash
./bin/build
./bin/test -V
cmake --install build --prefix ~/.local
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

## HTTP Endpoints (`:8765`)

All endpoints except `GET /health` require `X-Puck-Key: <secret>` and a LAN/loopback client IP:

- `GET /health` — liveness check
- `GET /state` — live Hyprland window/workspace + Omarchy theme palette
- `GET /deck` — context-aware tiles matched to the active Hyprland window
- `GET /apps` — dynamically discovered installed XDG `.desktop` apps (supports `?q=<filter>`)
- `POST /action` — execute allowlisted Omarchy actions (`workspace`, `window`, `apps`, `launch` with focus-or-launch, `media`, `volume`, `mic`, `lock`, `wake`, `notify`, `reminder`, `theme`, `toggle`, `screenshot`, `record`, `clipboard`, `dictate`, `shortcut`, `state`, `help`)

Allow LAN traffic if UFW is enabled:

```bash
sudo ufw allow from 192.168.0.0/16 to any port 8765 proto tcp comment 'Puck OS bridge'
```
