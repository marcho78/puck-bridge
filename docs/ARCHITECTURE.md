# Puck Architecture & API Reference

This document describes the architecture, configuration schema, HTTP/UDP protocol, desktop actions, `SKILL.md` capability engine, and security model of the native C++17 / Qt 6 Quick **Puck** Omarchy companion app.

---

## 1. Component Overview

All application code lives in `src/` and compiles into a static library (`puck_core`) shared by both the `puck` binary and the `puck_tests` test suite.

| File | Responsibility |
|------|----------------|
| `src/main.cpp` | Entry point. Selects headless `QCoreApplication` (`puck serve`, `--headless`, `--help`, `--version`) vs. GUI `QGuiApplication` + `QQmlApplicationEngine`, and supports offscreen visual-check capture (`OMARCHY_LOOK_SCREENSHOT`). |
| `src/backend.{h,cpp}` | Central `QObject` exposed to QML (`backend`). Owns atomic `config.json` persistence, secret generation/rotation, LAN IP detection (skipping VPN/container interfaces), live Hyprland UNIX event socket (`activewindow>>`, `workspace>>`), `AppCatalog`, `SkillCatalog`, `ActionRunner`, `BridgeServer`, unified `appProfiles()`, and activity logging. |
| `src/bridgeserver.{h,cpp}` | Embedded HTTP/1.1 LAN server (`QTcpServer`) + outbound UDP `:8766` discovery beacon running directly inside Qt's event loop. Enforces bounded header/body sizes, CIDR IP allowlist, and constant-time `X-Puck-Key` authentication. |
| `src/actions.{h,cpp}` | Asynchronous, non-blocking allowlisted action dispatcher (`QProcess` with timeout guards — never blocks the GUI thread and never invokes a shell). |
| `src/appcatalog.{h,cpp}` | Live XDG `.desktop` scanner, fuzzy/alias matcher, and icon rasterizer (`Qt6::Svg` / `QImage` → cached `LVGL v9 RGB565A8`). Watches application directories with `QFileSystemWatcher` (250 ms debounce). |
| `src/skillcatalog.{h,cpp}` | Auto-discovers and parses `SKILL.md` files (YAML frontmatter, Markdown tables, bullet lists, and fenced `sh`/`bash` code blocks), derives safe executable CLI prefixes, and blocks forbidden shell/system binaries. |
| `src/theme.{h,cpp}` | Follows Omarchy's active theme palette (`~/.local/state/omarchy/current/theme/colors.toml`), light/dark mode, and Hyprland `decoration:rounding` via Hyprland's `configreloaded` event. |
| `src/translator.{h,cpp}` | Follows `~/.config/omarchy/language` live with CLDR plural rules and automatic RTL layout direction (`src/i18n/*.json`). |
| `src/Main.qml` | Material 3 / macOS Settings Qt Quick UI: left navigation rail (`Apps & Skills`, `Activity`, `Connection`), Master-Detail App Profiles, Edit Shortcut / Edit Skill / Attach Skill dialogs, and help overlay. |

---

## 2. Configuration File Schema

Stored at `~/.config/puck/config.json` (override with `PUCK_CONFIG`).
Writes are atomic via `QSaveFile` (`setDirectWriteFallback(false)`) and restricted to owner-only permissions (`0600`). **Never commit this file to version control.**

```json
{
  "host": "0.0.0.0",
  "port": 8765,
  "name": "omarchy-desktop",
  "secret": "<32-char random URL-safe token>",
  "puck_ip": "192.168.1.50",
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
    "browser": ["omarchy", "launch", "browser"],
    "new_tab": ["@app", "Chromium", "wtype", "-M", "ctrl", "-k", "t", "-m", "ctrl"]
  },
  "skills": [
    {
      "name": "herdr-app",
      "app": "Herdr",
      "path": "/home/user/.agents/skills/herdr-app/SKILL.md"
    }
  ]
}
```

| Field | Default | Meaning |
|-------|---------|---------|
| `host` | `"0.0.0.0"` | Bind address (`BridgeServer` refuses non-loopback binding if `secret` is empty). |
| `port` | `8765` | TCP port for the LAN HTTP bridge. |
| `name` | System hostname | Friendly machine name broadcast over UDP `:8766` and returned by `/health` and `/state`. |
| `secret` | Auto-generated | Shared secret verified against `X-Puck-Key` in constant time. |
| `puck_ip` | `""` | Optional saved Puck LAN IP for quick-open Console links. |
| `allow_destructive` | `false` | Gates `reboot`, `shutdown`, and `logout` actions (`lock` is always allowed). |
| `notify_on_action` | `false` | When `true`, sends a brief desktop toast (`notify-send`) on executed actions. |
| `allowed_cidrs` | RFC1918 + loopback | Exact IPs or CIDR subnets permitted to call authenticated endpoints. |
| `shortcuts` | 4 starter entries | Map of lowercase shortcut names (`^[a-z0-9_-]{1,32}$`) to explicit `argv` arrays. Optional leading `"@app", "<AppName>"` scopes a shortcut to an app profile. |
| `skills` | `[]` | Attached `SKILL.md` profiles (re-parsed live from `path` on startup so updated skill files stay current). |

---

## 3. HTTP & UDP Protocol Reference

### UDP Discovery Beacon (Port `8766`)
Every 4 seconds while listening on a non-loopback address, `BridgeServer` broadcasts a compact JSON datagram to active LAN interfaces (skipping Docker/bridge/VPN virtual interfaces):

```json
{"service":"puck","hostname":"my-omarchy-pc","port":8765,"version":"0.1.0"}
```

No secret is ever included in UDP broadcasts.

### HTTP/1.1 Endpoints
All endpoints are aliased under `/v1/*`. Max header size: `4096` bytes. Max body size: `8192` bytes.

| Method | Path | Auth | Description |
|--------|------|------|-------------|
| `GET` | `/health` | None | Liveness probe: `{"ok":true,"service":"puck","version":"0.1.0","hostname":"..."}`. |
| `GET` | `/state` | `X-Puck-Key` + CIDR | Current Hyprland active window (`class`, `title`, `workspace`) and live Omarchy theme palette (`name`, `colors`). |
| `GET` | `/deck` | `X-Puck-Key` + CIDR | Context-aware touch tiles matched to the active Hyprland window (calls, media, or default) plus live window/theme info. |
| `GET` | `/apps` | `X-Puck-Key` + CIDR | Dynamically discovered installed `.desktop` apps (`id`, `name`, `generic`, `hasIcon`). Optional `?q=<query>` filter. |
| `GET` | `/apps/icon` | `X-Puck-Key` + CIDR | Rasterized desktop app icon (`?id=<desktop_id>&size=56`, clamped `24..96`). Returns raw `application/octet-stream` in **LVGL v9 `RGB565A8`** planar layout (`size*size*2` LE RGB565 bytes + `size*size` A8 alpha bytes), cached in memory. Returns `404` if the app has no icon file. |
| `GET` | `/skills` | `X-Puck-Key` + CIDR | Summary list of attached `SKILL.md` profiles (`name`, `app`, `description`, `prefixes`, `command_count`). |
| `POST` | `/action` | `X-Puck-Key` + CIDR | Execute an allowlisted desktop action. Body: `{"action":"<name>","arg":"<optional>"}`. |

### Error Status Codes
- `400 Bad Request` — malformed JSON, missing `action`, or rejected/failed action.
- `401 Unauthorized` — missing or invalid `X-Puck-Key`.
- `403 Forbidden` — client IP outside `allowed_cidrs` or command blocked by skill allowlist.
- `404 Not Found` — unknown route, unmatched app, or missing icon.
- `413 Payload Too Large` — headers > 4 KB or body > 8 KB.

---

## 4. Action Reference (`POST /action`)

| Action (Aliases) | Arguments | Underlying Mechanism |
|------------------|-----------|----------------------|
| `workspace` (`ws`) | `1`–`20`, `next`/`+1`/`right`, `prev`/`previous`/`-1`/`left`, `last`/`back`, `empty` | `hyprctl dispatch 'hl.dsp.focus({ workspace = "..." })'` |
| `window` (`win`) | `list`, `close`, `close <app>`, `fullscreen`, `float`, `move <1-20>`, `move <app> [to] [workspace] <1-20>`, `focus <query>` | `hyprctl -j clients` + Hyprland Lua `hl.dsp.window.*` / `hl.dsp.focus` |
| `apps` (`list_apps`) | optional keyword filter (e.g. `music`, `calc`, `obs`) | Searches live `AppCatalog` |
| `launch` (`open`, `app`) | `browser`, `browser <url>`, `<url>`, `terminal`, `files`, `screensaver`, `about`, `<app>`, `new <app>`, `<app> on workspace <1-20>` | User defaults via `omarchy launch ...`; all other apps matched via `AppCatalog` (exact, alias, prefix, substring, or typo-tolerant Levenshtein match), focusing/moving an existing matching Hyprland window class first or launching via `gtk-launch <desktop-id>` |
| `hotkey` (`keys`, `key`) | Key combo (e.g. `Ctrl+T`, `Super+Shift+S`, `Alt+F4`) | Builds validated `wtype -M ... -k ... -m ...` argv |
| `shortcut` (`command`, `macro`) | `list` or configured shortcut name | Runs the configured `argv` array from `config.json` |
| `skill` (`skills`) | `list`, `read <skill> [keyword]`, `run <skill> <command>` | Inspects attached `SKILL.md` profiles and runs commands matching the skill's allowlisted safe CLI prefixes (no shell) |
| `media` (`music`, `player`) | `toggle`, `play`, `pause`, `next`, `previous`, `stop`, `status` | `playerctl` or MPRIS D-Bus via `busctl --user` |
| `volume` (`audio`, `vol`) | `up`, `down`, `+N`, `-N`, `0`–`150%`, `mute`, `unmute`, `mute-toggle`, `switch`, `status` | `omarchy audio output volume ...` + `wpctl` |
| `mic` (`microphone`) | `toggle`, `mute`, `unmute`, `status` | `omarchy audio input mute` + `wpctl` |
| `lock` / `wake` | none | `omarchy system lock` / `omarchy system wake` |
| `reboot` / `shutdown` / `logout` | none (requires `allow_destructive = true`) | `omarchy system <action>` |
| `notify` | message text (up to 240 chars) | `notify-send -a "Puck OS"` |
| `reminder` (`remind`) | `<minutes> <message>`, `list`, `clear` | `omarchy reminder ...` |
| `theme` (`wallpaper`) | `current`, `colors`, `list`, `set <name>`, `bg next` | `Theme` palette + `omarchy theme ...` |
| `toggle` | `nightlight`, `dnd`, `idle [on\|off\|status]`, `bar [on\|off]`, `fullscreen [on\|off]`, `animations [on\|off]` | `omarchy toggle ...` |
| `screenshot` | `save` (default) or `copy` | `omarchy capture screenshot fullscreen <dest>` |
| `record` (`screenrecord`) | `start`, `stop`, `status` | `omarchy capture screenrecording ...` |
| `clipboard` (`clip`) | `get`, `set <text>` / `copy <text>` | `wl-paste --no-newline` / `wl-copy` |
| `dictate` (`type`) | text to type into active Wayland window | `wtype -- <text>` (falls back to `wl-copy`) |
| `bridge` (`daemon`, `service`) | `restart` | `systemctl --user restart puck.service` |
| `state` (`status`) | none | Returns live `DesktopContext` (window, workspace, theme) |
| `help` (`actions`) | none | Lists all supported actions, shortcuts, and attached skills |

---

## 5. Security Model

See [SECURITY.md](../SECURITY.md) for full details:
- **Zero shell execution:** Every subprocess runs via `QProcess` with explicit `argv` lists.
- **Skill command sandboxing:** Attached `SKILL.md` commands can only execute binaries matching the skill's explicit safe prefixes; shells and destructive utilities (`sh`, `bash`, `rm`, `sudo`, `curl`, `python`, `ssh`, etc.) are hard-blocked (`403 Forbidden`).
- **Authentication & network scoping:** Non-loopback binding requires a non-empty `secret`; `X-Puck-Key` uses constant-time comparison; client IPs are checked against `allowed_cidrs`.
- **Safe defaults:** Destructive power actions are disabled unless `allow_destructive` is explicitly enabled.
