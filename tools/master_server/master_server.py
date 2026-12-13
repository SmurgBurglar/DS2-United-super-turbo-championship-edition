#!/usr/bin/env python3
"""DS2 United master directory. Python 3.10+, standard library only.

The directory lists games and admits joiners. It never relays gameplay traffic.

Security model (see README.md):
  * The public listing carries no addresses. A host's IP:port is returned only by the join
    endpoint, after the password check for protected servers, or by the invite-code endpoint.
  * Every game gets an invite code (8 characters, rate-limited lookups). "Unlisted" games are
    hidden from the public listing and can only be joined by code.
  * A successful join also gets a ticket: HMAC-SHA256 under the host's own listing token over the
    listing id, the time and the joiner's address. The host's game checks it before it lets the
    joiner in, so the password and the invite code are enforced by the game too, and a ticket is
    worth nothing from another address (src/coop_ticket.h is the game's side).
  * A joiner that names its build (the in-game browser does) is refused when it is not the host's:
    a different DS2 United build cannot play together.
  * The advertised address is the TCP peer address (or, behind a trusted reverse proxy, the
    proxy's X-Forwarded-For). A client-supplied address is honoured only with --allow-advertise.
  * Non-public addresses are refused unless --allow-private-addresses is given (LAN/VPN/test use).
  * Per-IP rate limits, a listing cap per IP, a connection cap, socket timeouts, bounded password
    attempts, and scrypt runs outside the global lock with a concurrency limit.
  * The server speaks plain HTTP: put a TLS reverse proxy in front for public use.
"""
from __future__ import annotations

import argparse
import hashlib
import hmac
import ipaddress
import json
import secrets
import sys
import threading
import time
from dataclasses import dataclass
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

MAX_BODY = 16 * 1024
MAX_SERVERS = 2000
MAX_LISTINGS_PER_IP = 3
TTL_SECONDS = 90
MAX_CONNECTIONS = 128
REQUEST_TIMEOUT = 10          # seconds a client may stall on one socket read
SCRYPT_SLOTS = 4              # concurrent password hashes (each needs ~16 MiB)
MAX_PASSWORD = 128
JOIN_FAILURES = (5, 600)      # wrong passwords allowed per (server, IP) per 10 minutes
CODE_FAILURES = (10, 600)     # unknown invite codes allowed per IP per 10 minutes
INVITE_ALPHABET = "ABCDEFGHJKMNPQRSTUVWXYZ23456789"   # no I, L, O, 0, 1: easy to read out loud
INVITE_LEN = 8                # 31**8 (about 8.5e11) codes; guessing is rate limited


@dataclass
class Settings:
    allow_advertise: bool = False
    allow_private: bool = False
    trust_proxy: bool = False
    latest_version: str = ""      # --latest-version: the newest DS2 United release ("0.1.3")
    download_url: str = ""        # --download-url: where to get it (https:// only)


VERSION_PATTERN = r"\d{1,4}(?:\.\d{1,4}){0,3}"


def check_release(version: str, url: str) -> tuple[str, str]:
    """Validate --latest-version and --download-url; raise ValueError on anything odd."""
    import re
    version, url = (version or "").strip(), (url or "").strip()
    if version and not re.fullmatch(VERSION_PATTERN, version):
        raise ValueError("--latest-version must look like 0.1.3")
    if url and (not url.lower().startswith("https://") or len(url) > 160 or not re.fullmatch(r"[\x21-\x7e]+", url)):
        raise ValueError("--download-url must be an https:// address of at most 160 characters, without spaces")
    if url and not version:
        raise ValueError("--download-url needs --latest-version")
    return version, url


class TooMany(Exception):
    def __init__(self, message: str, retry_after: int = 60):
        super().__init__(message)
        self.retry_after = max(1, int(retry_after))


def _clean(value, limit: int) -> str:
    text = "".join(ch if ch.isprintable() else " " for ch in str(value))
    return " ".join(text.split())[:limit]


def _as_ipv4(text: str) -> ipaddress.IPv4Address:
    try:
        ip = ipaddress.ip_address(text)
    except ValueError:
        raise ValueError("could not determine your IPv4 address") from None
    if ip.version == 6:
        if ip.ipv4_mapped:
            return ip.ipv4_mapped
        raise ValueError("IPv6 hosts are not supported; the game uses IPv4 only")
    return ip


MODE_CHARS, DIFFICULTY_CHARS = 20, 16   # 0.1.3.407: the game type ("Survival") and difficulty ("Zealot")


def _details(data: dict) -> tuple[str, str]:
    """The optional game type and difficulty a host sends with its registration (cleaned text)."""
    return _clean(data.get("mode", ""), MODE_CHARS), _clean(data.get("difficulty", ""), DIFFICULTY_CHARS)


def _new_code() -> str:
    return "".join(secrets.choice(INVITE_ALPHABET) for _ in range(INVITE_LEN))


def format_code(code: str) -> str:
    return code[:4] + "-" + code[4:]


def normalize_code(text) -> str:
    """Accept 'abcd-efgh', 'ABCD EFGH', ... and return the canonical 8 characters (or '')."""
    code = "".join(ch for ch in str(text).upper() if ch not in "- \t")
    if len(code) != INVITE_LEN or any(ch not in INVITE_ALPHABET for ch in code):
        return ""
    return code


def _same(a: str, b: str) -> bool:
    return hmac.compare_digest(str(a).encode("utf-8"), str(b).encode("utf-8"))


TICKET_VERSION = "v1"


def make_ticket(token: str, sid: str, joiner_ip: str, issued: int | None = None, nonce: str | None = None) -> str:
    """v1.<id>.<issued unix s>.<nonce>.<joiner IPv4>.<mac>: the mac (32 hex) is HMAC-SHA256 under
    the listing token over everything before it. The host knows the token and checks it."""
    issued = int(time.time()) if issued is None else int(issued)
    nonce = secrets.token_hex(4) if nonce is None else nonce
    body = f"{TICKET_VERSION}.{sid}.{issued}.{nonce}.{joiner_ip}"
    mac = hmac.new(token.encode("utf-8"), body.encode("utf-8"), hashlib.sha256).hexdigest()[:32]
    return body + "." + mac


def _ticket_ip(ip: str) -> str:
    """The IPv4 a ticket is bound to (an IPv4-mapped IPv6 peer as its IPv4)."""
    try:
        return str(_as_ipv4(ip))
    except ValueError:
        return "0.0.0.0"


LAN_NETWORKS = tuple(ipaddress.IPv4Network(n) for n in ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16"))


def lan_address(value) -> str:
    """A host's own home-network address (RFC 1918 only), or "" for anything else."""
    try:
        addr = ipaddress.IPv4Address(str(value).strip())
    except ipaddress.AddressValueError:
        return ""
    return str(addr) if any(addr in n for n in LAN_NETWORKS) else ""


def _endpoint_for(snap: dict, ip: str) -> dict:
    """The host's address for this joiner. A joiner behind the host's own router (the same public
    address as the host) gets the host's LAN address: most home routers cannot send traffic to
    their own public address back inside (NAT loopback). Nobody else ever sees the LAN address."""
    lan = snap.get("lan_address", "")
    if lan and _ticket_ip(ip) == _ticket_ip(snap["owner"]) and _ticket_ip(ip) != "0.0.0.0":
        return {"address": lan, "game_port": snap["game_port"], "same_network": True}
    return {"address": snap["address"], "game_port": snap["game_port"]}


def _build_differs(data: dict, listed: str) -> bool:
    """Only exact in-game build ids are compared ("DS2 United 0.1.2 #<id>"): the desktop browser
    lets a host type any label, and such a listing is never refused for its label."""
    asked = data.get("build") if isinstance(data, dict) else None
    if not isinstance(asked, str) or " #" not in asked or " #" not in listed:
        return False
    return _clean(asked, 64) != listed


class RateLimiter:
    """Sliding-window counters keyed by arbitrary tuples. Memory is bounded."""

    def __init__(self):
        self.lock = threading.Lock()
        self.hits: dict[tuple, list[float]] = {}

    def _recent(self, key, window, now):
        q = self.hits.setdefault(key, [])
        cutoff = now - window
        while q and q[0] <= cutoff:
            q.pop(0)
        return q

    def _housekeeping(self, now):
        if len(self.hits) > 20000:
            for k in [k for k, q in self.hits.items() if not q or q[-1] < now - 700]:
                del self.hits[k]
            if len(self.hits) > 50000:   # sustained flood from many addresses: fail open, not out of memory
                self.hits.clear()

    def check(self, key, limit, window):
        now = time.monotonic()
        with self.lock:
            self._housekeeping(now)
            q = self._recent(key, window, now)
            if len(q) >= limit:
                raise TooMany("too many requests; try again later", q[0] + window - now + 1)

    def record(self, key):
        with self.lock:
            self.hits.setdefault(key, []).append(time.monotonic())

    def hit(self, key, limit, window):
        now = time.monotonic()
        with self.lock:
            self._housekeeping(now)
            q = self._recent(key, window, now)
            if len(q) >= limit:
                raise TooMany("too many requests; try again later", q[0] + window - now + 1)
            q.append(now)


class Directory:
    def __init__(self, settings: Settings | None = None):
        self.lock = threading.RLock()
        self.servers: dict[str, dict] = {}
        self.settings = settings or Settings()
        self.limiter = RateLimiter()
        self._scrypt = threading.BoundedSemaphore(SCRYPT_SLOTS)

    def _hash(self, password: str, salt: bytes) -> bytes:
        if not self._scrypt.acquire(timeout=3):
            raise RuntimeError("directory is busy; try again shortly")
        try:
            return hashlib.scrypt(password.encode("utf-8"), salt=salt, n=2**14, r=8, p=1, dklen=32)
        finally:
            self._scrypt.release()

    def _resolve_address(self, data: dict, peer_ip: str) -> tuple[str, bool]:
        advertise = str(data.get("advertise_address", "")).strip()
        ignored = False
        if advertise and self.settings.allow_advertise:
            try:
                addr = ipaddress.IPv4Address(advertise)
            except ipaddress.AddressValueError:
                raise ValueError("advertise_address must be a valid IPv4 address") from None
        else:
            ignored = bool(advertise)
            addr = _as_ipv4(peer_ip)
        if addr.is_multicast or addr.is_unspecified or addr.is_reserved:
            raise ValueError("that address cannot host a game")
        if not self.settings.allow_private and not addr.is_global:
            raise ValueError(f"{addr} is not a publicly routable address (LAN/VPN sessions need a "
                             "directory started with --allow-private-addresses)")
        return str(addr), ignored

    def register(self, data, peer_ip: str):
        if not isinstance(data, dict):
            raise ValueError("request body must be a JSON object")
        name = _clean(data.get("name", ""), 48)
        build = _clean(data.get("build", ""), 64)
        game_port = int(data.get("game_port", 0))
        max_players = max(2, min(8, int(data.get("max_players", 2))))
        password = str(data.get("password", ""))
        listed = data.get("listed", True) is not False
        if not name or not 1 <= game_port <= 65535 or not build:
            raise ValueError("name, valid game_port, and build are required")
        if len(password) > MAX_PASSWORD:
            raise ValueError("password is too long")
        address, ignored = self._resolve_address(data, peer_ip)
        lan = lan_address(data.get("lan_address", ""))
        mode, difficulty = _details(data)
        with self.lock:
            self._expire_locked(time.time())
            if len(self.servers) >= MAX_SERVERS:
                raise RuntimeError("directory is full")
            if sum(1 for e in self.servers.values() if e["owner"] == peer_ip) >= MAX_LISTINGS_PER_IP:
                raise TooMany("too many listings from this address", 30)
        salt, digest = ("", "")
        if password:
            raw_salt = secrets.token_bytes(16)
            salt, digest = raw_salt.hex(), self._hash(password, raw_salt).hex()
        sid, token = secrets.token_hex(8), secrets.token_urlsafe(32)
        entry = {"id": sid, "name": name, "address": address, "game_port": game_port,
                 "build": build, "players": 1, "max_players": max_players,
                 "protected": bool(password), "password_salt": salt, "password_hash": digest,
                 "token": token, "updated": time.time(), "owner": peer_ip, "listed": listed,
                 "lan_address": lan, "mode": mode, "difficulty": difficulty}
        with self.lock:
            self._expire_locked(time.time())
            if len(self.servers) >= MAX_SERVERS:
                raise RuntimeError("directory is full")
            if sum(1 for e in self.servers.values() if e["owner"] == peer_ip) >= MAX_LISTINGS_PER_IP:
                raise TooMany("too many listings from this address", 30)
            used = {e["invite"] for e in self.servers.values()}
            code = _new_code()
            while code in used:
                code = _new_code()
            entry["invite"] = code
            self.servers[sid] = entry
        result = {k: entry[k] for k in ("id", "token", "address", "game_port", "protected", "listed")}
        result["invite_code"] = format_code(code)
        result["advertise_ignored"] = ignored
        result["lan_address"] = lan
        return result

    def heartbeat(self, sid, token, data):
        players = int(data["players"]) if "players" in data else None
        with self.lock:
            e = self.servers.get(sid)
            if not e or not _same(e["token"], token):
                return False
            e["updated"] = time.time()
            if players is not None:
                e["players"] = max(1, min(e["max_players"], players))
            if "name" in data:
                e["name"] = _clean(data["name"], 48) or e["name"]
            # 0.1.3.407: what the host plays now and its difficulty; left as they were when not sent
            if "mode" in data:
                e["mode"] = _clean(data["mode"], MODE_CHARS)
            if "difficulty" in data:
                e["difficulty"] = _clean(data["difficulty"], DIFFICULTY_CHARS)
            return True

    def remove(self, sid, token):
        with self.lock:
            e = self.servers.get(sid)
            if not e or not _same(e["token"], token):
                return False
            del self.servers[sid]
            return True

    def listing(self):
        """Public listing: no address, no port, no owner, no invite code, no unlisted servers."""
        now = time.time()
        with self.lock:
            self._expire_locked(now)
            return [{k: e.get(k, "") for k in ("id", "name", "build", "players", "max_players", "protected", "mode", "difficulty")}
                    for e in sorted(self.servers.values(), key=lambda x: x["updated"], reverse=True)
                    if e["listed"]]

    def authorize_join(self, sid, password, ip: str = "", build: str | None = None):
        with self.lock:
            self._expire_locked(time.time())
            e = self.servers.get(str(sid))
            snap = dict(e) if e else None
        if snap is None:
            return None, "server_not_found"
        if _build_differs({"build": build}, snap["build"]):
            return {"build": snap["build"]}, "version_mismatch"
        if snap["protected"]:
            fail_key = ("fail", snap["id"], ip)
            self.limiter.check(fail_key, *JOIN_FAILURES)
            password = str(password)
            ok = False
            if len(password) <= MAX_PASSWORD:           # scrypt runs outside the directory lock
                digest = self._hash(password, bytes.fromhex(snap["password_salt"])).hex()
                ok = hmac.compare_digest(digest, snap["password_hash"])
            if not ok:
                self.limiter.record(fail_key)
                return None, "wrong_password"
        return {**_endpoint_for(snap, ip), "build": snap["build"],
                "ticket": make_ticket(snap["token"], snap["id"], _ticket_ip(ip))}, None

    def authorize_code(self, code, ip: str = "", build: str | None = None):
        """Join by invite code. The code is the secret: it admits without the server password."""
        fail_key = ("codefail", ip)
        self.limiter.check(fail_key, *CODE_FAILURES)
        wanted = normalize_code(code)
        snap = None
        with self.lock:
            self._expire_locked(time.time())
            if wanted:
                for e in self.servers.values():
                    if _same(e["invite"], wanted):
                        snap = dict(e)
        if snap is None:
            self.limiter.record(fail_key)
            return None, "code_not_found"
        if _build_differs({"build": build}, snap["build"]):
            return {"build": snap["build"], "name": snap["name"]}, "version_mismatch"
        return {**_endpoint_for(snap, ip), "build": snap["build"],
                "name": snap["name"], "ticket": make_ticket(snap["token"], snap["id"], _ticket_ip(ip))}, None

    def _expire_locked(self, now):
        for sid in [sid for sid, e in self.servers.items() if now - e["updated"] > TTL_SECONDS]:
            del self.servers[sid]


class Handler(BaseHTTPRequestHandler):
    server_version = "DS2UnitedMaster/1.1"
    timeout = REQUEST_TIMEOUT

    def log_message(self, fmt, *args):
        print("%s - %s" % (self.client_address[0], fmt % args))

    def _ip(self) -> str:
        peer = self.client_address[0]
        if self.server.settings.trust_proxy:
            last = self.headers.get("X-Forwarded-For", "").split(",")[-1].strip()
            if last:
                try:
                    return str(ipaddress.ip_address(last))
                except ValueError:
                    pass
        return peer

    def _send(self, status, payload, retry_after=None):
        body = json.dumps(payload, separators=(",", ":")).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        if retry_after:
            self.send_header("Retry-After", str(retry_after))
        self.end_headers()
        self.wfile.write(body)

    def _body(self):
        try:
            n = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            raise ValueError("invalid request body size") from None
        if n < 1 or n > MAX_BODY:
            raise ValueError("invalid request body size")
        data = json.loads(self.rfile.read(n))
        if not isinstance(data, dict):
            raise ValueError("request body must be a JSON object")
        return data

    def _guard(self, fn):
        """Run a request handler with uniform error mapping."""
        try:
            return fn()
        except TooMany as exc:
            return self._send(429, {"error": str(exc)}, exc.retry_after)
        except ValueError as exc:
            return self._send(400, {"error": str(exc)})
        except (TypeError, KeyError, AttributeError):
            return self._send(400, {"error": "invalid request"})
        except RuntimeError as exc:
            return self._send(503, {"error": str(exc)})
        except OSError:                      # client stalled, reset or vanished
            self.close_connection = True

    def do_GET(self):
        def run():
            path = self.path.split("?", 1)[0]
            if path == "/v1/servers":
                self.server.directory.limiter.hit(("list", self._ip()), 60, 60)
                return self._send(200, {"servers": self.server.directory.listing(),
                                        "ttl_seconds": TTL_SECONDS})
            if path == "/v1/version":     # the newest release, for the game's update notice
                self.server.directory.limiter.hit(("version", self._ip()), 30, 60)
                s = self.server.settings
                return self._send(200, {"latest": s.latest_version, "url": s.download_url})
            if path == "/v1/whoami":      # the address this directory sees for you (setup check)
                ip = self._ip()
                self.server.directory.limiter.hit(("whoami", ip), 30, 60)
                return self._send(200, {"address": ip})
            return self._send(404, {"error": "not_found"})
        self._guard(run)

    def do_POST(self):
        def run():
            parts = self.path.split("?", 1)[0].strip("/").split("/")
            ip, directory = self._ip(), self.server.directory
            if parts == ["v1", "servers", "register"]:
                directory.limiter.hit(("register", ip), 6, 600)
                return self._send(201, directory.register(self._body(), ip))
            if len(parts) == 4 and parts[:2] == ["v1", "servers"] and parts[3] == "heartbeat":
                directory.limiter.hit(("heartbeat", ip), 120, 60)
                data = self._body()
                ok = directory.heartbeat(parts[2], str(data.get("token", "")), data)
                return self._send(200 if ok else 403, {"ok": ok})
            if parts == ["v1", "join-code"]:
                directory.limiter.hit(("join", ip), 30, 60)
                data = self._body()
                result, error = directory.authorize_code(data.get("code", ""), ip, data.get("build"))
                if error == "version_mismatch":
                    return self._send(409, {"error": error, "build": result["build"]})
                if result:
                    return self._send(200, result)
                return self._send(404, {"error": error})
            if len(parts) == 4 and parts[:2] == ["v1", "servers"] and parts[3] == "join":
                directory.limiter.hit(("join", ip), 30, 60)
                data = self._body()
                result, error = directory.authorize_join(parts[2], data.get("password", ""), ip, data.get("build"))
                if error == "version_mismatch":
                    return self._send(409, {"error": error, "build": result["build"]})
                if result:
                    return self._send(200, result)
                return self._send(404 if error == "server_not_found" else 403, {"error": error})
            return self._send(404, {"error": "not_found"})
        self._guard(run)

    def do_DELETE(self):
        def run():
            parts = self.path.split("?", 1)[0].strip("/").split("/")
            if len(parts) == 3 and parts[:2] == ["v1", "servers"]:
                self.server.directory.limiter.hit(("delete", self._ip()), 30, 60)
                ok = self.server.directory.remove(parts[2], self.headers.get("X-Server-Token", ""))
                return self._send(200 if ok else 403, {"ok": ok})
            return self._send(404, {"error": "not_found"})
        self._guard(run)


class DirectoryServer(ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, address, handler, directory, settings, max_connections=MAX_CONNECTIONS):
        super().__init__(address, handler)
        self.directory = directory
        self.settings = settings
        self._slots = threading.BoundedSemaphore(max_connections)

    def process_request(self, request, client_address):
        if not self._slots.acquire(blocking=False):      # too many open connections: drop this one
            self.shutdown_request(request)
            return
        try:
            super().process_request(request, client_address)
        except BaseException:
            self._slots.release()
            raise

    def process_request_thread(self, request, client_address):
        try:
            super().process_request_thread(request, client_address)
        finally:
            self._slots.release()

    def handle_error(self, request, client_address):
        print("request error from %s: %s" % (client_address[0], sys.exc_info()[1]))


def make_server(host: str, port: int, settings: Settings | None = None,
                max_connections: int = MAX_CONNECTIONS) -> DirectoryServer:
    settings = settings or Settings()
    return DirectoryServer((host, port), Handler, Directory(settings), settings, max_connections)


def main():
    ap = argparse.ArgumentParser(description="DS2 United online server directory")
    ap.add_argument("--host", default="127.0.0.1",
                    help="address to listen on (default 127.0.0.1; behind a TLS proxy keep it that way)")
    ap.add_argument("--port", type=int, default=8787)
    ap.add_argument("--allow-private-addresses", action="store_true",
                    help="accept loopback/LAN/VPN addresses (local testing, private directories)")
    ap.add_argument("--allow-advertise", action="store_true",
                    help="honour a host-supplied advertise_address (private/trusted directories only)")
    ap.add_argument("--trust-proxy", action="store_true",
                    help="take the client IP from the last X-Forwarded-For entry; ONLY behind your own reverse proxy")
    ap.add_argument("--max-connections", type=int, default=MAX_CONNECTIONS)
    ap.add_argument("--latest-version", default="",
                    help="the newest DS2 United release (e.g. 0.1.3): older games show an update notice")
    ap.add_argument("--download-url", default="",
                    help="https:// address where that release is downloaded (shown in the notice)")
    args = ap.parse_args()
    try:
        latest, url = check_release(args.latest_version, args.download_url)
    except ValueError as exc:
        ap.error(str(exc))
    settings = Settings(args.allow_advertise, args.allow_private_addresses, args.trust_proxy, latest, url)
    httpd = make_server(args.host, args.port, settings, args.max_connections)
    print(f"DS2 United master directory listening on {args.host}:{args.port}")
    if args.host not in ("127.0.0.1", "localhost", "::1") and not args.trust_proxy:
        print("WARNING: plain HTTP is reachable from the network; passwords are not encrypted. "
              "Use a TLS reverse proxy for public use.")
    if args.trust_proxy and args.host not in ("127.0.0.1", "localhost", "::1"):
        print("WARNING: --trust-proxy is only safe if clients cannot reach this port directly.")
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        httpd.server_close()


if __name__ == "__main__":
    main()
