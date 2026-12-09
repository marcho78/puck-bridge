# Security Policy

## Security Architecture

Puck is designed for **private LAN use** between a Puck OS device and your Omarchy Linux machines:

1. **Authenticated LAN Bridge**
   - Non-loopback binding refuses to start without a non-empty shared secret.
   - `X-Puck-Key` headers are verified using constant-time byte comparison (`BridgeServer::constantTimeEquals`).
   - Incoming peer IPs are validated against `allowed_cidrs` (default: RFC 1918 private LANs + loopback, normalizing IPv4-mapped IPv6 addresses).
   - Unauthenticated `GET /health` and UDP `:8766` discovery beacons expose only `service`, `hostname`, `port`, and `version` — never secrets, window titles, or desktop state.

2. **Secret & Config Storage**
   - Runtime configuration lives exclusively in `~/.config/puck/config.json`, written atomically with `QSaveFile` and restricted to owner-only permissions (`0600`).
   - No SQLite databases, telemetry, cloud accounts, or hardcoded keys exist in this repository.
   - Rotating the bridge secret (`R` or **Connection → Rotate**) invalidates the previous key immediately.

3. **Zero Shell Execution & Skill Allowlisting**
   - Every desktop action and skill command executes via `QProcess` with an explicit `argv` array (`shell=False`); user and voice inputs are never interpolated into a shell.
   - `SkillCatalog` hard-blocks shells and dangerous binaries (`sh`, `bash`, `zsh`, `sudo`, `rm`, `dd`, `chmod`, `curl`, `wget`, `ssh`, `python`, `node`, etc.) and restricts execution to the attached skill's allowlisted prefixes.
   - Destructive system actions (`reboot`, `shutdown`, `logout`) are disabled by default (`allow_destructive: false`).

## Best Practices

- Keep UFW enabled and restrict port `8765/tcp` to your home LAN subnet (or your Puck's static DHCP lease IP).
- Do not expose port `8765` to the public internet without a VPN (e.g., WireGuard / Tailscale) or reverse-proxy TLS.
- Never commit `~/.config/puck/config.json` to any repository.

## Reporting a Vulnerability

Please open a private security advisory on GitHub (or contact the repository maintainers directly) rather than posting exploit details in a public issue.
