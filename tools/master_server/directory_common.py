#!/usr/bin/env python3
"""GUI-free helpers shared by the DS2 United directory clients (Tkinter browser and CLI).

Everything the directory sends back is untrusted: it is size-limited, type-checked and
sanitized here before it is shown or written into the player's DS2United.ini.
"""
from __future__ import annotations

import ipaddress
import json
import os
import re
import socket
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

MAX_RESPONSE = 1024 * 1024
SERVER_ID = re.compile(r"[0-9a-f]{16}")


class _NoRedirect(urllib.request.HTTPRedirectHandler):
    """A directory must not bounce the client to another host or scheme."""

    def redirect_request(self, req, fp, code, msg, headers, newurl):
        raise urllib.error.HTTPError(req.full_url, code, "redirects are not followed", headers, fp)


_OPENER = urllib.request.build_opener(_NoRedirect)


def clean_text(value, limit: int = 64) -> str:
    """Printable single-line text only; control characters and newlines become spaces."""
    text = "".join(ch if ch.isprintable() else " " for ch in str(value))
    return " ".join(text.split())[:limit]


def _host_kind(host: str) -> str:
    """'local' for localhost and non-public IP literals, 'public' for public IPs, else 'name'."""
    h = host.strip("[]")
    if h.lower() == "localhost":
        return "local"
    try:
        ip = ipaddress.ip_address(h)
    except ValueError:
        return "name"
    return "public" if ip.is_global else "local"


def check_master_url(value: str) -> str:
    """Validate the directory URL. Plain http:// is only accepted for local/private addresses."""
    value = (value or "").strip().rstrip("/")
    parts = urllib.parse.urlsplit(value)
    try:
        parts.port  # noqa: B018 - raises ValueError for a malformed port
    except ValueError:
        raise RuntimeError("The master URL has an invalid port.") from None
    if parts.scheme not in ("http", "https") or not parts.hostname:
        raise RuntimeError("Enter a master URL beginning with http:// or https://")
    if parts.username or parts.password:
        raise RuntimeError("The master URL must not contain a user name or password.")
    if parts.query or parts.fragment:
        raise RuntimeError("The master URL must not contain a query or fragment.")
    if parts.scheme == "http" and _host_kind(parts.hostname) != "local":
        raise RuntimeError("Plain http:// is only allowed for localhost and private-network addresses, "
                           "because passwords would travel unencrypted. Use an https:// directory URL.")
    return value


def master_is_local(url: str) -> bool:
    host = urllib.parse.urlsplit(url).hostname or ""
    return _host_kind(host) == "local"


def api(url, method="GET", data=None, headers=None, timeout=8):
    raw = None if data is None else json.dumps(data).encode("utf-8")
    req = urllib.request.Request(url, data=raw, method=method, headers={
        "Content-Type": "application/json", **(headers or {})})
    try:
        with _OPENER.open(req, timeout=timeout) as response:
            body = response.read(MAX_RESPONSE + 1)
    except urllib.error.HTTPError as exc:
        try:
            msg = str(json.loads(exc.read(65536).decode("utf-8")).get("error", exc))
        except Exception:
            msg = str(exc)
        raise RuntimeError(clean_text(msg, 200)) from exc
    except urllib.error.URLError as exc:
        raise RuntimeError("Could not reach the directory: " + clean_text(exc.reason, 160)) from exc
    except OSError as exc:
        raise RuntimeError("Network error: " + clean_text(exc, 160)) from exc
    if len(body) > MAX_RESPONSE:
        raise RuntimeError("The directory's response is too large.")
    try:
        parsed = json.loads(body.decode("utf-8")) if body else {}
    except ValueError:
        raise RuntimeError("The directory sent an invalid response.") from None
    if not isinstance(parsed, dict):
        raise RuntimeError("The directory sent an unexpected response.")
    return parsed


def sanitize_listing(rows) -> list[dict]:
    """Keep only well-formed rows; every field is re-typed and cleaned for display."""
    out = []
    for row in rows if isinstance(rows, list) else []:
        if not isinstance(row, dict):
            continue
        sid = row.get("id")
        if not isinstance(sid, str) or not SERVER_ID.fullmatch(sid):
            continue
        try:
            players = int(row.get("players", 1))
            max_players = int(row.get("max_players", 2))
        except (TypeError, ValueError):
            continue
        out.append({"id": sid, "name": clean_text(row.get("name", ""), 48),
                    "build": clean_text(row.get("build", ""), 64),
                    "players": max(0, min(99, players)), "max_players": max(1, min(99, max_players)),
                    "protected": bool(row.get("protected")),
                    "mode": clean_text(row.get("mode", ""), 20),
                    "difficulty": clean_text(row.get("difficulty", ""), 16)})
        if len(out) >= 2000:
            break
    return out


LAN_NETWORKS = tuple(ipaddress.IPv4Network(n) for n in ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16"))


def local_lan_address() -> str:
    """This PC's home-network address (RFC 1918), or "". A UDP connect sends nothing; it only
    picks the route. Sent with a registration so players behind the same router can join."""
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.connect(("192.0.2.1", 9))
            ip = ipaddress.IPv4Address(s.getsockname()[0])
    except (OSError, ValueError):
        return ""
    return str(ip) if any(ip in n for n in LAN_NETWORKS) else ""


def validate_endpoint(address, port, master_url: str, same_network: bool = False) -> str:
    """Return a safe 'a.b.c.d:port' string or raise. Nothing from the directory is trusted.
    same_network: the directory says the host is behind this PC's own router; its home-network
    (RFC 1918) address is then taken from a public directory too, and nothing else private."""
    try:
        ip = ipaddress.IPv4Address(str(address).strip())
    except ipaddress.AddressValueError:
        raise RuntimeError("The directory returned an invalid host address; nothing was changed.") from None
    try:
        number = int(port)
    except (TypeError, ValueError):
        raise RuntimeError("The directory returned an invalid port; nothing was changed.") from None
    if not 1 <= number <= 65535:
        raise RuntimeError("The directory returned an invalid port; nothing was changed.")
    if ip.is_multicast or ip.is_unspecified or ip.is_reserved:
        raise RuntimeError("The directory returned an address that cannot host a game; nothing was changed.")
    if same_network is True and any(ip in n for n in LAN_NETWORKS):
        return f"{ip}:{number}"
    if not master_is_local(master_url) and not ip.is_global:
        raise RuntimeError("This public directory returned a private or local address. "
                           "Refusing to write it (it could point the game at your own network).")
    return f"{ip}:{number}"


def read_ini_value(path: Path, section: str, key: str, default=""):
    current = None
    try:
        for line in Path(path).read_text(encoding="utf-8-sig", errors="replace").splitlines():
            s = line.strip()
            if s.startswith("[") and s.endswith("]"):
                current = s[1:-1].strip().lower()
            elif current == section.lower() and "=" in line:
                k, v = line.split("=", 1)
                if k.strip().lower() == key.lower():
                    return v.split(";", 1)[0].strip()
    except OSError:
        pass
    return default


def set_join_address(path, endpoint: str, ticket: str = "") -> None:
    """Set [Coop] JoinAddress and JoinTicket (the directory's join ticket for that host; empty
    clears it). Validates both, keeps the line endings, backs the INI up once
    (DS2United.ini.before-online-join.bak) and replaces the file atomically."""
    if not re.fullmatch(r"\d{1,3}(?:\.\d{1,3}){3}:\d{1,5}", endpoint or ""):
        raise RuntimeError("Refusing to write an invalid join address.")
    ticket = ticket or ""
    if ticket and not re.fullmatch(r"v1\.[0-9a-f]{16}\.\d{1,12}\.[0-9a-z]{1,32}\.\d{1,3}(?:\.\d{1,3}){3}\.[0-9a-f]{32}", ticket):
        raise RuntimeError("Refusing to write an invalid join ticket.")
    path = Path(path)
    raw = path.read_bytes()
    try:
        text = raw.decode("utf-8-sig")
    except UnicodeDecodeError:
        raise RuntimeError("The selected INI is not UTF-8 text; it was not modified.") from None
    eol = "\r\n" if "\r\n" in text else "\n"
    lines = text.splitlines()
    section = None
    found = None
    for i, line in enumerate(lines):
        s = line.strip()
        if s.startswith("[") and s.endswith("]"):
            section = s[1:-1].strip().lower()
        elif section == "coop" and "=" in line:
            if line.split("=", 1)[0].strip().lower() == "joinaddress" and found is None:
                lines[i] = "JoinAddress=" + endpoint
                found = i
    if found is None:
        raise RuntimeError("Could not find [Coop] JoinAddress in the selected INI.")
    # JoinTicket: the line in [Coop] if there is one, else right after JoinAddress
    section = None
    placed = False
    for i, line in enumerate(lines):
        s = line.strip()
        if s.startswith("[") and s.endswith("]"):
            section = s[1:-1].strip().lower()
        elif section == "coop" and "=" in line and line.split("=", 1)[0].strip().lower() == "jointicket":
            lines[i] = "JoinTicket=" + ticket
            placed = True
            break
    if not placed:
        lines.insert(found + 1, "JoinTicket=" + ticket)
    backup = path.with_name(path.name + ".before-online-join.bak")
    if not backup.exists():
        backup.write_bytes(raw)
    tmp = path.with_name(path.name + ".tmp")
    try:
        tmp.write_bytes((eol.join(lines) + eol).encode("utf-8"))
        os.replace(tmp, path)
    finally:
        if tmp.exists():
            try:
                tmp.unlink()
            except OSError:
                pass


# ---------------------------------------------------------------- remembered settings

def settings_path() -> Path:
    base = os.environ.get("APPDATA") or os.environ.get("XDG_CONFIG_HOME") or str(Path.home() / ".config")
    return Path(base) / "DS2UnitedOnline" / "settings.json"


_SETTING_KEYS = {"master_url": 200, "ini_path": 500, "host_name": 48, "build_label": 64}


def load_settings(path: Path | None = None) -> dict:
    """Remembered, non-secret preferences. Passwords and invite codes are never stored."""
    try:
        data = json.loads((path or settings_path()).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}
    if not isinstance(data, dict):
        return {}
    out = {k: str(data[k])[:limit] for k, limit in _SETTING_KEYS.items() if isinstance(data.get(k), str)}
    if isinstance(data.get("list_publicly"), bool):
        out["list_publicly"] = data["list_publicly"]
    return out


def save_settings(values: dict, path: Path | None = None) -> None:
    target = path or settings_path()
    keep = {k: str(values[k])[:limit] for k, limit in _SETTING_KEYS.items() if values.get(k)}
    if isinstance(values.get("list_publicly"), bool):
        keep["list_publicly"] = values["list_publicly"]
    tmp = target.with_name(target.name + ".tmp")
    try:
        target.parent.mkdir(parents=True, exist_ok=True)
        tmp.write_text(json.dumps(keep, indent=2), encoding="utf-8")
        os.replace(tmp, target)
    except OSError:
        pass        # remembering settings is a convenience, never an error


# ---------------------------------------------------------------- finding DS2United.ini

_GAME_DIR = "Dead Space 2"


def steam_libraries() -> list[Path]:
    """Steam install folders: registry (Windows), the usual defaults, and libraryfolders.vdf."""
    roots: list[Path] = []
    try:
        import winreg  # type: ignore[import-not-found]
        for hive, sub, name in ((winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam", "SteamPath"),
                                (winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\WOW6432Node\Valve\Steam", "InstallPath"),
                                (winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\Valve\Steam", "InstallPath")):
            try:
                with winreg.OpenKey(hive, sub) as key:
                    roots.append(Path(winreg.QueryValueEx(key, name)[0]))
            except OSError:
                pass
    except ImportError:
        pass
    for env in ("ProgramFiles(x86)", "ProgramFiles"):
        if os.environ.get(env):
            roots.append(Path(os.environ[env]) / "Steam")
    roots += [Path.home() / ".steam" / "steam", Path.home() / ".local" / "share" / "Steam"]
    libraries: list[Path] = []
    for root in roots:
        libraries.append(root)
        vdf = root / "steamapps" / "libraryfolders.vdf"
        try:
            text = vdf.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        for match in re.finditer(r'"path"\s+"([^"]+)"', text):
            libraries.append(Path(match.group(1).replace("\\\\", "\\")))
    seen, unique = set(), []
    for lib in libraries:
        key = str(lib).lower()
        if key not in seen:
            seen.add(key)
            unique.append(lib)
    return unique


def find_game_ini(libraries: list[Path] | None = None, extra_dirs: list[Path] | None = None) -> Path | None:
    """Locate plugins\\DS2United.ini: nearby folders first, then every Steam library."""
    candidates: list[Path] = []
    for d in extra_dirs or []:
        candidates += [d / "DS2United.ini", d / "plugins" / "DS2United.ini"]
    for lib in libraries if libraries is not None else steam_libraries():
        game = lib / "steamapps" / "common" / _GAME_DIR
        candidates += [game / "plugins" / "DS2United.ini", game / "DS2United.ini"]
    for c in candidates:
        try:
            if c.is_file():
                return c
        except OSError:
            continue
    return None


def nearby_dirs() -> list[Path]:
    here = Path(__file__).resolve().parent
    return [Path.cwd(), here, *list(here.parents)[:3]]


# ---------------------------------------------------------------- "Check my setup"

def local_ip() -> str | None:
    """This PC's outbound IPv4. A UDP connect() sends nothing; it only selects a route."""
    import socket
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.connect(("192.0.2.1", 9))
            return s.getsockname()[0]
    except OSError:
        return None


def udp_port_status(ports) -> dict:
    """'free' if we can bind the UDP port (the game is probably not hosting), else 'in use'."""
    import socket
    result = {}
    for port in ports:
        try:
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
                s.bind(("0.0.0.0", int(port)))
            result[port] = "free"
        except OSError:
            result[port] = "in use"
    return result


def classify_network(visible: str, local: str | None) -> tuple[str, str]:
    """Plain-language verdict from the address the directory sees and this PC's own address."""
    try:
        seen = ipaddress.IPv4Address(visible)
    except ipaddress.AddressValueError:
        return "unknown", "Could not work out the address the directory sees for you."
    if seen.is_loopback:
        return "local-directory", ("The directory runs on this PC, so this only tests local play. "
                                   "Friends can't reach you through it.")
    if seen in ipaddress.ip_network("100.64.0.0/10"):
        return "overlay-or-cgnat", ("The directory sees you in the 100.64.x.x range. On Tailscale that is fine for "
                                    "friends on your tailnet. On a home connection it usually means your internet "
                                    "provider shares one address between customers (CGNAT): port forwarding will not "
                                    "work, so use a VPN overlay such as Tailscale or ZeroTier.")
    if not seen.is_global:
        return "same-network", ("The directory sees you on a private network (LAN or VPN). Players on that same "
                                "network can join; players elsewhere cannot.")
    if local and local == visible:
        return "direct", ("This PC has a public address, so there is no router in the way. Allow Dead Space 2 "
                          "through the Windows firewall.")
    return "nat", ("You are behind a router (NAT). Players on the internet can only reach you if you forward the "
                   "three UDP ports to this PC" + (f" ({local})" if local else "") + ", or if you both use a VPN "
                   "overlay such as Tailscale, ZeroTier or Hamachi (no forwarding needed).")


def describe_setup(visible: str, local: str | None, ports: dict, hosting_hint: bool = True) -> str:
    code, verdict = classify_network(visible, local)
    lines = [f"The directory sees you as: {visible}", f"This PC's own address: {local or 'unknown'}", "", verdict, ""]
    lines.append("Game ports on this PC (UDP):")
    for port, state in ports.items():
        lines.append(f"  {port}: {state}")
    if hosting_hint:
        if all(s == "in use" for s in ports.values()):
            lines.append("All three look in use: the game is probably hosting right now.")
        elif all(s == "free" for s in ports.values()):
            lines.append("All three look free: start Host Co-op in the game, then run this check again.")
        else:
            lines.append("Only some ports are in use. Another program may be using one of them; "
                         "change [Coop] Port in DS2United.ini if the game fails to host.")
    lines += ["", "Limit of this check: it cannot prove the ports are reachable from the internet "
                  "(UDP can't be tested from outside unless the game answers). "
                  "The real test is a friend joining; if that fails, recheck forwarding or use a VPN."]
    return "\n".join(lines)
