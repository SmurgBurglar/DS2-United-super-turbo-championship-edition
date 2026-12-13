#!/usr/bin/env python3
"""0.1.3.407: the game type and difficulty from the game to a real directory and back.

Starts tools/master_server/master_server.py on loopback, registers a game with the body the
in-game code writes (coop_browser_menu_tests --bodies), sends its heartbeat (Survival, Zealot),
registers an older host that sends neither, and has the in-game parser read the listing:

    py -3 tests/browser_menu_live_check.py build\\coop_browser_menu_tests.exe
"""
from __future__ import annotations

import json
import subprocess
import sys
import tempfile
import threading
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools" / "master_server"))

import master_server  # noqa: E402


def call(base, path, method="GET", raw=None):
    req = urllib.request.Request(base + path, data=raw, method=method, headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=10) as r:
        return r.read()


def main(binary: str) -> int:
    server = master_server.make_server("127.0.0.1", 0, master_server.Settings(allow_private=True))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    base = f"http://127.0.0.1:{server.server_address[1]}"
    try:
        register, heartbeat = subprocess.run([binary, "--bodies"], check=True, capture_output=True, text=True).stdout.splitlines()[:2]
        info = json.loads(call(base, "/v1/servers/register", "POST", register.encode()))
        listing = json.loads(call(base, "/v1/servers"))
        assert listing["servers"][0]["mode"] == "Lobby", listing
        call(base, f"/v1/servers/{info['id']}/heartbeat", "POST", heartbeat.replace("TOKEN", info["token"]).encode())
        call(base, "/v1/servers/register", "POST",
             json.dumps({"name": "Old host", "game_port": 27016, "build": "b0"}).encode())
        body = call(base, "/v1/servers")
        with tempfile.NamedTemporaryFile("wb", suffix=".json", delete=False) as f:
            f.write(body)
        print(subprocess.run([binary, "--listing", f.name], check=True, capture_output=True, text=True).stdout, end="")
        Path(f.name).unlink()
    finally:
        server.shutdown()
        server.server_close()
    print("browser_menu_live_check: passed")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else str(ROOT / "build" / "coop_browser_menu_tests.exe")))
