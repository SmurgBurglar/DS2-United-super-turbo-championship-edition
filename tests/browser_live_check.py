#!/usr/bin/env python3
"""Feed real answers of tools/master_server/master_server.py to the in-game browser's parser.

Starts a directory on loopback, publishes a protected listed game and an unlisted one, then
saves the answers (listing, registration, join, invite code, a refusal) as KIND<TAB>JSON lines
and runs the compiled tests/coop_browser_tests binary on them:

    py -3 tests/browser_live_check.py build\\coop_browser_tests.exe
"""
from __future__ import annotations

import json
import subprocess
import sys
import tempfile
import threading
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools" / "master_server"))

import master_server  # noqa: E402


def call(base, path, method="GET", data=None, headers=None):
    raw = None if data is None else json.dumps(data).encode()
    req = urllib.request.Request(base + path, data=raw, method=method,
                                 headers={"Content-Type": "application/json", **(headers or {})})
    try:
        with urllib.request.urlopen(req, timeout=5) as r:
            return r.status, r.read().decode()
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode()


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    settings = master_server.Settings(allow_private=True)
    httpd = master_server.make_server("127.0.0.1", 0, settings)
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    base = f"http://127.0.0.1:{httpd.server_address[1]}"
    lines = []
    try:
        status, body = call(base, "/v1/servers/register", "POST", {
            "name": "Ishimura é crew", "game_port": 27015, "build": "DS2 United 0.1.2",
            "max_players": 4, "password": "hunter2", "listed": True})
        assert status == 201, body
        lines.append(("register", body))
        listed = json.loads(body)
        status, body = call(base, "/v1/servers/register", "POST", {
            "name": "friends only", "game_port": 27115, "build": "DS2 United 0.1.2", "listed": False})
        assert status == 201, body
        lines.append(("register", body))
        unlisted = json.loads(body)
        status, body = call(base, "/v1/servers/" + listed["id"] + "/heartbeat", "POST", {"token": listed["token"], "players": 3})
        assert status == 200, body
        lines.append(("body", body))
        status, body = call(base, "/v1/servers")
        assert status == 200 and "friends only" not in body, body
        lines.append(("list", body))
        status, body = call(base, "/v1/servers/" + listed["id"] + "/join", "POST", {"password": "wrong"})
        assert status == 403, body
        lines.append(("error", body))
        status, body = call(base, "/v1/servers/" + listed["id"] + "/join", "POST", {"password": "hunter2"})
        assert status == 200, body
        lines.append(("join", body))
        status, body = call(base, "/v1/join-code", "POST", {"code": unlisted["invite_code"].lower()})
        assert status == 200, body
        lines.append(("code", body))
        status, body = call(base, "/v1/join-code", "POST", {"code": "AAAA-AAAA"})
        assert status == 404, body
        lines.append(("error", body))
        status, body = call(base, "/v1/servers/" + listed["id"], "DELETE", headers={"X-Server-Token": listed["token"]})
        assert status == 200, body
    finally:
        httpd.shutdown()
        httpd.server_close()
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "answers.txt"
        path.write_text("".join(f"{k}\t{b}\n" for k, b in lines), encoding="utf-8")
        return subprocess.call([sys.argv[1], str(path)])


if __name__ == "__main__":
    sys.exit(main())
