# Puck Architecture & API Reference

This document describes everything implemented in the native C++ / Qt Quick **Puck** Omarchy companion app.

---

## 1. Component Overview

All application code lives flat in `src/` and is compiled into a static library (`puck_core`) shared by both the `puck` executable and the `puck_tests` test binary.

| File | Responsibility |
|------|----------------|
| `src/main.cpp` | Entry point. Selects headless `QCoreApplication` (`puck serve`, `--headless`, `--help`, `--version`) vs. GUI `QGuiApplication` + `QQmlApplicationEngine`, and handles the `OMARCHY_LOOK_SCREENSHOT` offscreen visual-check harness. |
| `src/backend.{h,cpp}` | Central `QObject` exposed to QML (`backend`). Owns atomic `config.json` persistence, secret generation/rotation, LAN IP detection, live Hyprland UNIX event socket (`activewindow>>`, `workspace>>`), `AppCatalog`, `ActionRunner`, `BridgeServer`, shortcuts, and live activity feed. |
| `src/bridgeserver.{h,cpp}` | Embedded HTTP/1.1 LAN server (`QTcpServer`) running directly inside Qt's event loop. Enforces bounded header/body sizes, CIDR IP allowlist, and constant-time `X-Puck-Key` authentication. |
| `src/actions.{h,cpp}` | Asynchronous, non-blocking allowlisted action dispatcher (`QProcess` with timeout guards — never blocks the GUI thread and never invokes a shell). |
| `src/appcatalog.{h,cpp}` | Live XDG `.desktop` scanner and fuzzy matcher. Watches application directories with `QFileSystemWatcher` (250 ms debounce, zero polling). |
| `src/theme.{h,cpp}` | Follows Omarchy's active theme palette (`~/.local/state/omarchy/current/theme/colors.toml`), light/dark mode, and Hyprland `decoration:rounding` via Hyprland's `configreloaded` event. |
| `src/translator.{h,cpp}` | Follows `~/.config/omarchy/language` live with CLDR plural rules and automatic RTL layout direction (`src/i18n/*.json`). |
| `src/Main.qml` | Two-pane keyboard-first Qt Quick UI (left connection/pairing/context rail + right Activity & Shortcuts stack, custom dialogs, help overlay). |

---

## 2. Configuration File Schema

Stored at `~/.config/puck/config.json` (override with `PUCK_CONFIG` environment variable).
Writes are atomic via `QSaveFile` with `setDirectWriteFallback(false)` and restricted to owner-only permissions (`0600`).

```json
{
  "host": "0.0.0.0",
  "port": 8765,
  "secret": "<32-char random URL-safe token>",
  "puck_ip": "192.168.1.134",
  "allow_destructive": false,
  "notify_on_action": false,
  "allowed_cidrs": [
    "192.168.0.0/16",
    "10.0.0.0/8",
    "172.16.0.0/12",
    "127.0.0.1/8",
    "::1/128"
  ],
  "shortcuts": {
    "focus": ["omarchy", "toggle", "notification", "silencing"],
    "bg_next": ["omarchy", "theme", "bg", "next"],
    "terminal": ["omarchy", "launch", "terminal"],
    "browser": ["omarchy", "launch", "browser"]
  }
}
```

| Field | Default | Meaning |
|-------|---------|---------|
| `host` | `"0.0.0.0"` | Bind address (`BridgeServer` refuses non-loopback binding if `secret` is empty). |
| `port` | `8765` | TCP port for the LAN bridge. |
| `secret` | Auto-generated | Shared secret verified against `X-Puck-Key` in constant time. |
| `puck_ip` | `""` | Optional saved Puck LAN IP used by the **Puck Console** quick-open button. |
| `allow_destructive` | `false` | Gates `reboot`, `shutdown`, and `logout` actions (`lock` is always allowed). |
| `notify_on_action` | `false` | When `true`, sends a brief desktop toast (`notify-send`) on executed actions. |
| `allowed_cidrs` | RFC1918 + loopback | Exact IPs or CIDR subnets permitted to call authenticated endpoints. |
| `shortcuts` | 4 starter entries | Map of lowercase shortcut names (`^[a-z0-9_-]{1,32}$`) to explicit `argv` arrays. |

---

## 3. HTTP API Reference

All endpoints are served over HTTP/1.1 (`Connection: close`, `Cache-Control: no-store`, `Content-Type: application/json; charset=utf-8`) and aliased under `/v1/*`.
Max header size: `4096` bytes. Max body size: `8192` bytes.

| Method | Path | Auth | Description |
|--------|------|------|-------------|
| `GET` | `/health` | None | Liveness probe: `{"ok":true,"service":"puck","version":"0.1.0"}`. |
| `GET` | `/state` | `X-Puck-Key` + CIDR | Current Hyprland active window (`class`, `title`, `workspace`) and live Omarchy theme palette (`name`, `colors`). |
| `GET` | `/deck` | `X-Puck-Key` + CIDR | Context-aware touch tiles matched to the active Hyprland window (calls, media, or default) plus live window/theme info. |
| `GET` | `/apps` | `X-Puck-Key` + CIDR | Dynamically discovered installed `.desktop` apps. Optional `?q=<query>` fuzzy filter. |
| `POST` | `/action` | `X-Puck-Key` + CIDR | Execute an allowlisted desktop action. Body: `{"action":"<name>","arg":"<optional>"}`. |

### Error Status Codes
- `400 Bad Request` — malformed JSON, missing `action`, or rejected/failed action.
- `401 Unauthorized` — missing or invalid `X-Puck-Key`.
- `403 Forbidden` — client IP outside `allowed_cidrs`.
- `404 Not Found` — unknown route.
- `413 Payload Too Large` — headers > 4 KB or body > 8 KB.

---

## 4. Action Reference (`POST /action`)

Responses are kept compact so they fit cleanly within Puck OS's 1500-byte HTTP tool buffer.

| Action (Aliases) | Arguments | Underlying Mechanism |
|------------------|-----------|----------------------|
| `workspace` (`ws`) | `1`–`20`, `next`/`+1`/`right`, `prev`/`previous`/`-1`/`left`, `last`/`back`, `empty` | `hyprctl dispatch 'hl.dsp.focus({ workspace = "..." })'` (`r+1`, `r-1`, `previous_per_monitor`, `empty`, or number) |
| `window` (`win`) | `list`, `close`, `fullscreen`, `float`, `move <1-20>`, `focus <query>` | `hyprctl -j clients` + Omarchy Hyprland Lua `hl.dsp.window.*` / `hl.dsp.focus({ window = "address:..." })` |
| `apps` (`list_apps`) | optional keyword filter (e.g. `music`, `calc`, `obs`) | Searches live `AppCatalog` (returns up to 25 names unfiltered, or top 12 rich matches when filtered) |
| `launch` (`open`, `app`) | `browser`, `browser <url>`, `<http/https url>`, `terminal`, `files`, `screensaver`, `about`, `<any installed app>`, `new <app>` | User defaults via `omarchy launch ...`; all other apps fuzzy-matched via `AppCatalog`, focusing an existing Hyprland window first (unless prefixed with `new `) or launching via `gtk-launch <desktop-id>` |
| `media` (`music`, `player`) | `toggle`, `play`, `pause`, `next`, `previous`, `stop`, `status` | `playerctl` if installed, otherwise zero-dependency MPRIS D-Bus via `busctl --user` |
| `volume` (`audio`, `vol`) | `up`, `down`, `+N`, `-N`, `0`–`150%`, `mute`, `unmute`, `mute-toggle`, `switch`, `status` | `omarchy audio output volume ...` (shows Omarchy OSD) + `wpctl` |
| `mic` (`microphone`) | `toggle`, `mute`, `unmute`, `status` | `omarchy audio input mute` (drives hardware mic-mute LED) + `wpctl` |
| `lock` / `wake` | none | `omarchy system lock` / `omarchy system wake` |
| `reboot` / `shutdown` / `logout` | none (requires `allow_destructive = true`) | `omarchy system <action>` |
| `notify` | message text (up to 240 chars) | `notify-send -a "Puck OS"` |
| `reminder` (`remind`) | `<minutes> <message>`, `list`, `clear` | `omarchy reminder ...` |
| `theme` (`wallpaper`) | `current`, `colors`, `list`, `set <name>`, `bg next` | `Theme` palette + `omarchy theme ...` |
| `toggle` | `nightlight`, `dnd`, `idle [on\|off\|status]`, `bar [on\|off]`, `fullscreen [on\|off]`, `animations [on\|off]` | `omarchy toggle ...` |
| `screenshot` | `save` (default) or `copy` | `omarchy capture screenshot fullscreen <dest>` |
| `record` (`screenrecord`) | `start`, `stop`, `status` | `omarchy capture screenrecording ...` |
| `clipboard` (`clip`) | `get` (up to 900 chars), `set <text>` / `copy <text>` | `wl-paste --no-newline` / `wl-copy` |
| `dictate` (`type`) | text to type into the active Wayland window (up to 1000 chars) | `wtype -- <text>` (falls back to `wl-copy`) |
| `shortcut` (`command`, `macro`) | `list` or configured shortcut name | Runs the configured `argv` array from `config.json` detached |
| `state` (`status`) | none | Returns live `DesktopContext` (window, workspace, theme colors) |
| `help` (`actions`) | none | Lists all supported actions and configured shortcut names |

---

## 5. Dynamic XDG App Discovery

`AppCatalog` scans standard XDG application directories in strict precedence order:
1. `~/.local/share/applications` (user apps & Omarchy web apps)
2. `~/.local/share/flatpak/exports/share/applications`
3. `$XDG_DATA_DIRS/applications` (defaults to `/usr/local/share/applications`, `/usr/share/applications`)
4. `/var/lib/flatpak/exports/share/applications`

- User-level `Hidden=true` or `NoDisplay=true` overrides mask lower-priority system entries.
- Matching ranks exact `Name` / ID / `StartupWMClass` > normalized compact match > prefix > substring > `GenericName` > `Keywords` > multi-word token match.
- `QFileSystemWatcher` automatically re-scans whenever `.desktop` files are added, changed, or removed.

---

## 6. Security Model

- **Zero shell execution**: Every subprocess runs via `QProcess` with explicit `argv` lists (`shell=False` equivalent). No user or LLM input is ever interpolated into a shell command.
- **Strict input validation**: Workspace numbers, URLs (`http`/`https` only), Hyprland window hex addresses (`^0x[0-9a-fA-F]{1,20}$`), theme tokens, and shortcut names are validated before dispatch.
- **Authentication & network scoping**: Non-loopback binding requires a non-empty `secret`; `X-Puck-Key` uses constant-time comparison; client IPs are checked against `allowed_cidrs` (IPv4-mapped IPv6 addresses are normalized before subnet matching).
- **Safe defaults**: Destructive power actions (`reboot`, `shutdown`, `logout`) are disabled unless explicitly enabled in `config.json`.
- **Isolated tests**: `tests/puck_tests.cpp` exercises config persistence, injection rejection, live loopback HTTP auth/endpoints, Hyprland event socket deck morphing, XDG discovery + live watcher refresh, Theme, Translator, i18n catalogs, and offscreen `Main.qml` keyboard interactions without touching real desktop state.
