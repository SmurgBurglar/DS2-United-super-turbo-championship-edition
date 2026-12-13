"""Tests for the DS2 United master directory and its client helpers (no network beyond loopback)."""
import http.client
import http.server
import json
import socket
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "master_server"))
import directory_common as dc  # noqa: E402
import master_server as ms  # noqa: E402


class Running:
    def __init__(self, **flags):
        self.server = ms.make_server("127.0.0.1", 0, ms.Settings(**flags))
        self.port = self.server.server_address[1]
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)

    def __enter__(self):
        self.thread.start()
        return self

    def __exit__(self, *exc):
        self.server.shutdown()
        self.server.server_close()

    def call(self, method, path, body=None, headers=None):
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=10)
        raw = None if body is None else (body if isinstance(body, bytes) else json.dumps(body).encode())
        h = {"Content-Type": "application/json", **(headers or {})}
        conn.request(method, path, raw, h)
        r = conn.getresponse()
        data = r.read()
        conn.close()
        return r.status, (json.loads(data) if data else {}), dict(r.getheaders())

    def register(self, **extra):
        body = {"name": "Test", "game_port": 27015, "build": "b1", **extra}
        return self.call("POST", "/v1/servers/register", body)


class DirectoryTests(unittest.TestCase):
    def test_public_listing_has_no_address_or_port(self):
        with Running(allow_private=True) as s:
            self.assertEqual(s.register(password="pw")[0], 201)
            status, body, _ = s.call("GET", "/v1/servers")
            self.assertEqual(status, 200)
            row = body["servers"][0]
            self.assertNotIn("address", row)
            self.assertNotIn("game_port", row)
            self.assertNotIn("owner", row)
            self.assertTrue(row["protected"])

    def test_game_type_and_difficulty_are_listed_and_follow_heartbeats(self):
        with Running(allow_private=True) as s:
            info = s.register(mode="Lobby", difficulty="")[1]
            row = s.call("GET", "/v1/servers")[1]["servers"][0]
            self.assertEqual((row["mode"], row["difficulty"]), ("Lobby", ""))
            hb = {"token": info["token"], "players": 2, "mode": "Survival\n" + "x" * 40, "difficulty": "Zealot"}
            self.assertEqual(s.call("POST", f"/v1/servers/{info['id']}/heartbeat", hb)[0], 200)
            row = s.call("GET", "/v1/servers")[1]["servers"][0]
            self.assertEqual(row["mode"], ("Survival " + "x" * 40)[:20])
            self.assertEqual((row["difficulty"], row["players"]), ("Zealot", 2))
            # a heartbeat without them (an older game) keeps what was there
            self.assertEqual(s.call("POST", f"/v1/servers/{info['id']}/heartbeat", {"token": info["token"]})[0], 200)
            self.assertEqual(s.call("GET", "/v1/servers")[1]["servers"][0]["difficulty"], "Zealot")
            # an older host that sends neither still lists, with empty fields
            s.register(name="Old")
            old = [r for r in s.call("GET", "/v1/servers")[1]["servers"] if r["name"] == "Old"][0]
            self.assertEqual((old["mode"], old["difficulty"]), ("", ""))
            clean = dc.sanitize_listing([{"id": info["id"], "mode": "a\tb", "difficulty": 7}])[0]
            self.assertEqual((clean["mode"], clean["difficulty"]), ("a b", "7"))

    def test_password_gates_the_endpoint(self):
        with Running(allow_private=True) as s:
            sid = s.register(password="secret")[1]["id"]
            self.assertEqual(s.call("POST", f"/v1/servers/{sid}/join", {"password": "nope"})[0], 403)
            status, body, _ = s.call("POST", f"/v1/servers/{sid}/join", {"password": "secret"})
            self.assertEqual((status, body["address"], body["game_port"]), (200, "127.0.0.1", 27015))

    def test_wrong_passwords_are_limited(self):
        with Running(allow_private=True) as s:
            sid = s.register(password="secret")[1]["id"]
            codes = [s.call("POST", f"/v1/servers/{sid}/join", {"password": "x"})[0] for _ in range(6)]
            self.assertEqual(codes, [403] * 5 + [429])
            status, _, headers = s.call("POST", f"/v1/servers/{sid}/join", {"password": "secret"})
            self.assertEqual(status, 429)
            self.assertIn("Retry-After", headers)

    def test_private_addresses_refused_by_default(self):
        with Running() as s:
            status, body, _ = s.register()
            self.assertEqual(status, 400)
            self.assertIn("not a publicly routable", body["error"])

    def test_advertise_address_ignored_unless_allowed(self):
        with Running(allow_private=True) as s:
            status, body, _ = s.register(advertise_address="8.8.8.8")
            self.assertEqual((status, body["address"], body["advertise_ignored"]), (201, "127.0.0.1", True))
        with Running(allow_private=True, allow_advertise=True) as s:
            status, body, _ = s.register(advertise_address="8.8.8.8")
            self.assertEqual((status, body["address"], body["advertise_ignored"]), (201, "8.8.8.8", False))
            self.assertEqual(s.register(advertise_address="224.0.0.1")[0], 400)
            self.assertEqual(s.register(advertise_address="1.2.3.4\nX=1")[0], 400)

    def test_trusted_proxy_uses_last_forwarded_entry(self):
        with Running(trust_proxy=True) as s:
            status, body, _ = s.call(
                "POST", "/v1/servers/register", {"name": "T", "game_port": 27015, "build": "b"},
                {"X-Forwarded-For": "10.0.0.9, 8.8.4.4"})
            self.assertEqual((status, body["address"]), (201, "8.8.4.4"))
        with Running(allow_private=True) as s:      # header ignored when the proxy is not trusted
            status, body, _ = s.call("POST", "/v1/servers/register", {"name": "T", "game_port": 27015, "build": "b"},
                                     {"X-Forwarded-For": "8.8.4.4"})
            self.assertEqual(body["address"], "127.0.0.1")

    def test_listings_per_ip_are_capped(self):
        with Running(allow_private=True) as s:
            codes = [s.register(name=f"n{i}")[0] for i in range(ms.MAX_LISTINGS_PER_IP + 1)]
            self.assertEqual(codes, [201] * ms.MAX_LISTINGS_PER_IP + [429])

    def test_text_is_sanitized(self):
        with Running(allow_private=True) as s:
            s.register(name="Bad\r\nname\x07\x1b[31m", build="b\x00uild")
            row = s.call("GET", "/v1/servers")[1]["servers"][0]
            for field in ("name", "build"):
                self.assertTrue(row[field].isprintable(), row[field])

    def test_bad_bodies_are_rejected_cleanly(self):
        with Running(allow_private=True) as s:
            self.assertEqual(s.call("POST", "/v1/servers/register", b"[1,2]")[0], 400)
            self.assertEqual(s.call("POST", "/v1/servers/register", b"not json")[0], 400)
            self.assertEqual(s.call("POST", "/v1/servers/register", {"name": "x", "game_port": "abc", "build": "b"})[0], 400)
            self.assertEqual(s.call("GET", "/nope")[0], 404)
            self.assertEqual(s.call("GET", "/v1/servers")[0], 200)   # still serving

    def test_token_required_for_heartbeat_and_delete(self):
        with Running(allow_private=True) as s:
            info = s.register()[1]
            self.assertEqual(s.call("POST", f"/v1/servers/{info['id']}/heartbeat", {"token": "wrong"})[0], 403)
            self.assertEqual(s.call("POST", f"/v1/servers/{info['id']}/heartbeat", {"token": "wé"})[0], 403)
            self.assertEqual(s.call("DELETE", f"/v1/servers/{info['id']}", headers={"X-Server-Token": "x"})[0], 403)
            self.assertEqual(s.call("DELETE", f"/v1/servers/{info['id']}", headers={"X-Server-Token": info["token"]})[0], 200)

    def test_stalled_client_is_disconnected(self):
        old = ms.Handler.timeout
        ms.Handler.timeout = 1
        try:
            with Running(allow_private=True) as s:
                sock = socket.create_connection(("127.0.0.1", s.port), timeout=5)
                sock.sendall(b"POST /v1/servers/register HTTP/1.1\r\nContent-Length: 100\r\n\r\n{")
                start = time.monotonic()
                try:
                    sock.recv(4096)             # the server must close or answer, not hang
                except ConnectionResetError:
                    pass
                self.assertLess(time.monotonic() - start, 4)
                sock.close()
        finally:
            ms.Handler.timeout = old

    def test_password_hashing_does_not_block_the_directory(self):
        d = ms.Directory(ms.Settings(allow_private=True))
        info = d.register({"name": "x", "game_port": 1, "build": "b", "password": "pw"}, "127.0.0.1")
        slow = threading.Event()
        real = d._hash

        def slow_hash(password, salt):
            slow.set()
            time.sleep(1.0)
            return real(password, salt)

        d._hash = slow_hash
        t = threading.Thread(target=lambda: d.authorize_join(info["id"], "pw", "127.0.0.1"))
        t.start()
        slow.wait(2)
        start = time.monotonic()
        d.listing()
        self.assertLess(time.monotonic() - start, 0.3)
        t.join()


class InviteCodeTests(unittest.TestCase):
    def test_every_game_gets_a_code_that_joins_without_the_password(self):
        with Running(allow_private=True) as s:
            info = s.register(password="secret")[1]
            self.assertRegex(info["invite_code"], r"^[A-HJKMNP-Z2-9]{4}-[A-HJKMNP-Z2-9]{4}$")
            for typed in (info["invite_code"], info["invite_code"].lower(), info["invite_code"].replace("-", " ")):
                status, body, _ = s.call("POST", "/v1/join-code", {"code": typed})
                self.assertEqual((status, body["address"], body["game_port"], body["name"]), (200, "127.0.0.1", 27015, "Test"))

    def test_unlisted_games_are_hidden_but_joinable_by_code(self):
        with Running(allow_private=True) as s:
            hidden = s.register(name="Hidden", listed=False)[1]
            s.register(name="Shown")
            names = [r["name"] for r in s.call("GET", "/v1/servers")[1]["servers"]]
            self.assertEqual(names, ["Shown"])
            self.assertFalse(hidden["listed"])
            self.assertEqual(s.call("POST", "/v1/join-code", {"code": hidden["invite_code"]})[0], 200)

    def test_listing_never_leaks_codes(self):
        with Running(allow_private=True) as s:
            info = s.register()[1]
            raw = json.dumps(s.call("GET", "/v1/servers")[1])
            self.assertNotIn(info["invite_code"].replace("-", ""), raw.replace("-", ""))
            self.assertNotIn("invite", raw)

    def test_guessing_codes_is_limited(self):
        with Running(allow_private=True) as s:
            s.register()
            codes = [s.call("POST", "/v1/join-code", {"code": "AAAA-AAAA"})[0] for _ in range(11)]
            self.assertEqual(codes, [404] * ms.CODE_FAILURES[0] + [429])

    def test_malformed_codes_are_not_found(self):
        with Running(allow_private=True) as s:
            s.register()
            for bad in ("", "short", "ABCD-EFG0", "ABCD-EFGHJ", None, 12345678):
                self.assertEqual(s.call("POST", "/v1/join-code", {"code": bad})[0], 404, bad)

    def test_code_stops_working_when_the_game_is_removed(self):
        with Running(allow_private=True) as s:
            info = s.register()[1]
            s.call("DELETE", f"/v1/servers/{info['id']}", headers={"X-Server-Token": info["token"]})
            self.assertEqual(s.call("POST", "/v1/join-code", {"code": info["invite_code"]})[0], 404)

    def test_whoami_reports_the_visible_address(self):
        with Running() as s:
            self.assertEqual(s.call("GET", "/v1/whoami")[1], {"address": "127.0.0.1"})
        with Running(trust_proxy=True) as s:
            self.assertEqual(s.call("GET", "/v1/whoami", headers={"X-Forwarded-For": "1.1.1.1, 8.8.4.4"})[1],
                             {"address": "8.8.4.4"})


class TicketAndBuildTests(unittest.TestCase):
    """The game's own checks (src/coop_ticket.h) rest on these: a join ticket under the host's
    listing token, bound to the joiner's address; a joiner of another build is refused."""

    def _host(self, srv, **extra):
        body = {"name": "Host", "game_port": 27015, "build": "DS2 United 0.1.2 #AB12CD34EF56", "password": "pw"}
        body.update(extra)
        status, reg, _ = srv.call("POST", "/v1/servers/register", body)
        self.assertEqual(status, 201)
        return reg

    def test_join_and_code_return_a_ticket_the_host_can_check(self):
        import hashlib, hmac
        with Running(allow_private=True) as srv:
            reg = self._host(srv)
            status, joined, _ = srv.call("POST", f"/v1/servers/{reg['id']}/join", {"password": "pw"})
            self.assertEqual(status, 200)
            for ticket in (joined["ticket"], srv.call("POST", "/v1/join-code", {"code": reg["invite_code"]})[1]["ticket"]):
                version, sid, issued, nonce, ip, mac = ticket.split(".", 5)[0], *ticket.split(".")[1:4], ".".join(ticket.split(".")[4:8]), ticket.split(".")[-1]
                self.assertEqual((version, sid, ip), ("v1", reg["id"], "127.0.0.1"))
                self.assertLess(abs(int(issued) - time.time()), 5)
                body = ticket.rsplit(".", 1)[0]
                want = hmac.new(reg["token"].encode(), body.encode(), hashlib.sha256).hexdigest()[:32]
                self.assertEqual(mac, want)
            # a wrong password gets no ticket
            status, refused, _ = srv.call("POST", f"/v1/servers/{reg['id']}/join", {"password": "nope"})
            self.assertEqual(status, 403)
            self.assertNotIn("ticket", refused)

    def test_a_joiner_behind_the_hosts_router_gets_the_lan_address(self):
        d = ms.Directory(ms.Settings(allow_private=True))
        body = {"name": "Host", "game_port": 27015, "build": "DS2 United 0.1.2 #AB12CD34EF56", "password": "pw",
                "lan_address": "192.168.1.2"}
        reg = d.register(dict(body), "157.211.138.26")
        self.assertEqual(reg["lan_address"], "192.168.1.2")
        # same public address as the host: the LAN address, marked, and a ticket for that public address
        same, err = d.authorize_join(reg["id"], "pw", "157.211.138.26")
        self.assertIsNone(err)
        self.assertEqual((same["address"], same["game_port"], same["same_network"]), ("192.168.1.2", 27015, True))
        self.assertEqual(".".join(same["ticket"].split(".")[4:8]), "157.211.138.26")
        same_code, _ = d.authorize_code(reg["invite_code"], "::ffff:157.211.138.26")
        self.assertEqual(same_code["address"], "192.168.1.2")
        # anybody else: the public address, and no word of the LAN
        other, _ = d.authorize_join(reg["id"], "pw", "198.51.100.9")
        self.assertEqual(other["address"], "157.211.138.26")
        self.assertNotIn("same_network", other)
        self.assertNotIn("192.168", json.dumps(d.listing()))
        # only home-network addresses are kept
        for bad in ("8.8.8.8", "127.0.0.1", "100.64.0.1", "169.254.1.1", "not an ip", 5):
            r = d.register(dict(body, lan_address=bad, name="Other"), "157.211.138.27")
            self.assertEqual(r["lan_address"], "")
            j, _ = d.authorize_join(r["id"], "pw", "157.211.138.27")
            self.assertEqual(j["address"], "157.211.138.27")
            d.remove(r["id"], r["token"])
        # the desktop browser takes the LAN address only when marked
        self.assertEqual(dc.validate_endpoint("192.168.1.2", 27015, "https://dir.example.org", True), "192.168.1.2:27015")
        with self.assertRaises(RuntimeError):
            dc.validate_endpoint("192.168.1.2", 27015, "https://dir.example.org")
        with self.assertRaises(RuntimeError):
            dc.validate_endpoint("127.0.0.1", 27015, "https://dir.example.org", True)
        mine = dc.local_lan_address()        # "" or this machine's RFC 1918 address, never anything else
        self.assertTrue(mine == "" or ms.lan_address(mine) == mine)

    def test_version_answer_and_release_flags(self):
        with Running(allow_private=True) as srv:
            status, body, _ = srv.call("GET", "/v1/version")
            self.assertEqual((status, body), (200, {"latest": "", "url": ""}))
        with Running(allow_private=True, latest_version="0.1.3", download_url="https://example.org/ds2") as srv:
            status, body, _ = srv.call("GET", "/v1/version")
            self.assertEqual((status, body), (200, {"latest": "0.1.3", "url": "https://example.org/ds2"}))
        self.assertEqual(ms.check_release(" 0.1.3 ", ""), ("0.1.3", ""))
        for version, url in (("0.1.3-beta", ""), ("v0.2", ""), ("0.2", "http://example.org"), ("0.2", "https://a b"),
                             ("", "https://example.org"), ("0.2", "https://" + "a" * 160)):
            with self.assertRaises(ValueError):
                ms.check_release(version, url)

    def test_ticket_format_is_fixed(self):
        # the vector src/coop_ticket.h's tests check against
        t = ms.make_ticket("secret-token", "0123456789abcdef", "203.0.113.7", issued=1700000000, nonce="a1b2c3d4")
        self.assertEqual(t, "v1.0123456789abcdef.1700000000.a1b2c3d4.203.0.113.7.97a323959fe4156421250f20a0a8590c")

    def test_another_build_is_refused_with_the_hosts(self):
        with Running(allow_private=True) as srv:
            reg = self._host(srv)
            status, body, _ = srv.call("POST", f"/v1/servers/{reg['id']}/join", {"password": "pw", "build": "DS2 United 0.1.2 #FFFFFFFFFFFF"})
            self.assertEqual((status, body["error"], body["build"]), (409, "version_mismatch", "DS2 United 0.1.2 #AB12CD34EF56"))
            self.assertNotIn("address", body)
            status, body, _ = srv.call("POST", "/v1/join-code", {"code": reg["invite_code"], "build": "DS2 United 0.1.3 #000000000000"})
            self.assertEqual((status, body["error"]), (409, "version_mismatch"))
            self.assertNotIn("address", body)
            # a free-text label (the desktop browser's) is never refused for its label
            self.assertEqual(srv.call("POST", f"/v1/servers/{reg['id']}/join", {"password": "pw", "build": "my build"})[0], 200)
        with Running(allow_private=True) as srv:
            reg = self._host(srv, build="Friday night game")
            self.assertEqual(srv.call("POST", f"/v1/servers/{reg['id']}/join", {"password": "pw", "build": "DS2 United 0.1.2 #AB12CD34EF56"})[0], 200)
            # the same build, or none named (the desktop browser), joins
            self.assertEqual(srv.call("POST", f"/v1/servers/{reg['id']}/join", {"password": "pw", "build": "DS2 United 0.1.2 #AB12CD34EF56"})[0], 200)
            self.assertEqual(srv.call("POST", f"/v1/servers/{reg['id']}/join", {"password": "pw"})[0], 200)

    def test_mismatch_is_checked_before_the_password(self):
        # a wrong build never learns whether the password was right, and costs no password attempt
        with Running(allow_private=True) as srv:
            reg = self._host(srv)
            for _ in range(8):
                self.assertEqual(srv.call("POST", f"/v1/servers/{reg['id']}/join", {"password": "x", "build": "DS2 United 0.1.2 #999999999999"})[0], 409)
            self.assertEqual(srv.call("POST", f"/v1/servers/{reg['id']}/join", {"password": "pw"})[0], 200)


class SetupHelperTests(unittest.TestCase):
    def test_find_game_ini_prefers_nearby_then_steam_libraries(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            lib = tmp / "SteamLibrary"
            ini = lib / "steamapps" / "common" / "Dead Space 2" / "plugins" / "DS2United.ini"
            ini.parent.mkdir(parents=True)
            ini.write_text("[Coop]\n")
            self.assertEqual(dc.find_game_ini([lib]), ini)
            self.assertIsNone(dc.find_game_ini([tmp / "nope"]))
            near = tmp / "near"
            (near / "plugins").mkdir(parents=True)
            (near / "plugins" / "DS2United.ini").write_text("[Coop]\n")
            self.assertEqual(dc.find_game_ini([lib], extra_dirs=[near]), near / "plugins" / "DS2United.ini")

    def test_settings_roundtrip_drops_unknown_keys_and_never_keeps_secrets(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "sub" / "settings.json"
            dc.save_settings({"master_url": "https://d.example", "host_name": "Me", "password": "hunter2",
                              "invite_code": "ABCD-EFGH", "list_publicly": False}, path)
            self.assertNotIn("hunter2", path.read_text())
            self.assertNotIn("ABCD", path.read_text())
            self.assertEqual(dc.load_settings(path), {"master_url": "https://d.example", "host_name": "Me",
                                                      "list_publicly": False})
            path.write_text("not json")
            self.assertEqual(dc.load_settings(path), {})

    def test_network_verdicts(self):
        cases = {("8.8.8.8", "192.168.1.4"): "nat", ("8.8.8.8", "8.8.8.8"): "direct",
                 ("100.80.1.1", "100.80.1.1"): "overlay-or-cgnat", ("127.0.0.1", None): "local-directory",
                 ("10.1.1.1", "10.1.1.1"): "same-network", ("nonsense", None): "unknown"}
        for (visible, local), expected in cases.items():
            self.assertEqual(dc.classify_network(visible, local)[0], expected, (visible, local))

    def test_setup_report_is_honest_about_its_limits(self):
        report = dc.describe_setup("8.8.8.8", "192.168.1.4", {27015: "free", 28015: "free", 29015: "free"})
        self.assertIn("forward", report)
        self.assertIn("cannot prove", report)
        self.assertIn("Host Co-op", report)
        self.assertIn("probably hosting", dc.describe_setup("8.8.8.8", "8.8.8.8", {1: "in use", 2: "in use", 3: "in use"}))

    def test_udp_port_status_sees_a_bound_port(self):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.bind(("0.0.0.0", 0))
            port = s.getsockname()[1]
            self.assertEqual(dc.udp_port_status([port])[port], "in use")


class ClientHelperTests(unittest.TestCase):
    def test_master_url_policy(self):
        self.assertEqual(dc.check_master_url("http://127.0.0.1:8787/"), "http://127.0.0.1:8787")
        self.assertEqual(dc.check_master_url("http://192.168.1.5:8787"), "http://192.168.1.5:8787")
        self.assertEqual(dc.check_master_url("http://localhost:8787"), "http://localhost:8787")
        self.assertEqual(dc.check_master_url("https://dir.example.org"), "https://dir.example.org")
        for bad in ("http://dir.example.org", "http://8.8.8.8:8787", "ftp://x", "https://u:p@dir.example.org",
                    "https://dir.example.org/?a=b", "dir.example.org", "http://127.0.0.1:99999"):
            with self.assertRaises(RuntimeError, msg=bad):
                dc.check_master_url(bad)

    def test_endpoint_validation_blocks_injection_and_lan_pivots(self):
        self.assertEqual(dc.validate_endpoint("8.8.8.8", 27015, "https://dir.example.org"), "8.8.8.8:27015")
        self.assertEqual(dc.validate_endpoint("192.168.1.9", "27015", "http://127.0.0.1:8787"), "192.168.1.9:27015")
        for addr, port in (("1.2.3.4\nWeaponCap=1", 27015), ("8.8.8.8", "1\nX=2"), ("8.8.8.8", 0),
                           ("224.0.0.1", 1), ("0.0.0.0", 1), ("example.org", 1)):
            with self.assertRaises(RuntimeError, msg=f"{addr!r}:{port!r}"):
                dc.validate_endpoint(addr, port, "https://dir.example.org")
        with self.assertRaises(RuntimeError):       # public directory pointing at the player's own LAN
            dc.validate_endpoint("192.168.1.9", 27015, "https://dir.example.org")

    def test_listing_is_retyped_and_cleaned(self):
        rows = dc.sanitize_listing([
            {"id": "0123456789abcdef", "name": "A\nB", "build": "x", "players": "2", "max_players": 4, "protected": 1},
            {"id": "../../etc", "name": "bad"}, "junk", {"id": "0123456789abcdef", "players": "NaN"}])
        self.assertEqual(len(rows), 1)
        self.assertEqual((rows[0]["name"], rows[0]["players"], rows[0]["protected"]), ("A B", 2, True))
        self.assertEqual(dc.sanitize_listing({"not": "a list"}), [])

    def test_set_join_address_is_safe_and_preserves_the_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            ini = Path(tmp) / "DS2United.ini"
            original = b"[Other]\r\nJoinAddress=keep\r\n[Coop]\r\nPort=27015\r\nJoinAddress=\r\n[End]\r\nA=1\r\n"
            ini.write_bytes(original)
            dc.set_join_address(ini, "8.8.8.8:27015")
            self.assertEqual(ini.read_bytes(),
                             b"[Other]\r\nJoinAddress=keep\r\n[Coop]\r\nPort=27015\r\nJoinAddress=8.8.8.8:27015\r\nJoinTicket=\r\n[End]\r\nA=1\r\n")
            self.assertEqual((Path(tmp) / "DS2United.ini.before-online-join.bak").read_bytes(), original)
            dc.set_join_address(ini, "9.9.9.9:1")        # second write keeps the first backup
            self.assertEqual((Path(tmp) / "DS2United.ini.before-online-join.bak").read_bytes(), original)
            with self.assertRaises(RuntimeError):
                dc.set_join_address(ini, "1.2.3.4:5\nEvil=1")
            self.assertFalse(list(Path(tmp).glob("*.tmp")))
            self.assertEqual(dc.read_ini_value(ini, "Coop", "JoinAddress"), "9.9.9.9:1")

    def test_set_join_address_writes_the_ticket(self):
        ticket = ms.make_ticket("secret-token", "0123456789abcdef", "203.0.113.7", issued=1700000000, nonce="a1b2c3d4")
        with tempfile.TemporaryDirectory() as tmp:
            ini = Path(tmp) / "DS2United.ini"
            ini.write_bytes(b"[Coop]\nJoinAddress=\nAutoStart=1\n")
            dc.set_join_address(ini, "8.8.8.8:27015", ticket)
            self.assertEqual(ini.read_bytes(), b"[Coop]\nJoinAddress=8.8.8.8:27015\nJoinTicket=" + ticket.encode() + b"\nAutoStart=1\n")
            # a second join replaces the line, a join without a ticket clears it
            dc.set_join_address(ini, "9.9.9.9:1")
            self.assertEqual(ini.read_bytes(), b"[Coop]\nJoinAddress=9.9.9.9:1\nJoinTicket=\nAutoStart=1\n")
            for bad in (ticket + "\nEvil=1", "v1.x", ticket.upper()):
                with self.assertRaises(RuntimeError):
                    dc.set_join_address(ini, "8.8.8.8:27015", bad)
            self.assertEqual(dc.read_ini_value(ini, "Coop", "JoinTicket"), "")

    def test_non_utf8_ini_is_left_alone(self):
        with tempfile.TemporaryDirectory() as tmp:
            ini = Path(tmp) / "DS2United.ini"
            data = b"[Coop]\nJoinAddress=\n; caf\xe9\n"
            ini.write_bytes(data)
            with self.assertRaises(RuntimeError):
                dc.set_join_address(ini, "8.8.8.8:27015")
            self.assertEqual(ini.read_bytes(), data)

    def test_redirects_are_not_followed(self):
        class Redirector(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                self.send_response(302)
                self.send_header("Location", "http://127.0.0.1:1/")
                self.end_headers()
            def log_message(self, *a):
                pass
        srv = http.server.HTTPServer(("127.0.0.1", 0), Redirector)
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        try:
            with self.assertRaises(RuntimeError):
                dc.api(f"http://127.0.0.1:{srv.server_address[1]}/v1/servers")
        finally:
            srv.shutdown()
            srv.server_close()


if __name__ == "__main__":
    unittest.main()
