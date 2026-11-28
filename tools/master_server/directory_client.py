#!/usr/bin/env python3
"""Command-line client for the DS2 United master directory."""
import argparse
import json
import sys
import time

from directory_common import api, local_lan_address, check_master_url, clean_text, sanitize_listing, validate_endpoint


def main():
    p = argparse.ArgumentParser(description="DS2 United server browser / host registration helper")
    p.add_argument("--master", default="https://ds2-master.duckdns.org", help="master server base URL")
    sub = p.add_subparsers(dest="cmd", required=True)
    sub.add_parser("list")
    h = sub.add_parser("host")
    h.add_argument("--name", required=True)
    h.add_argument("--port", type=int, required=True)
    h.add_argument("--build", required=True)
    h.add_argument("--max-players", type=int, default=2)
    h.add_argument("--password", default="")
    h.add_argument("--advertise", default="", help="IPv4 to advertise (only honoured by directories that allow it)")
    h.add_argument("--unlisted", action="store_true", help="hide from the public list; players need the invite code")
    j = sub.add_parser("join")
    j.add_argument("server_id")
    j.add_argument("--password", default="")
    c = sub.add_parser("join-code", help="look up a game by invite code")
    c.add_argument("code")
    a = p.parse_args()
    base = check_master_url(a.master)
    if a.cmd == "list":
        rows = sanitize_listing(api(base + "/v1/servers").get("servers", []))
        if not rows:
            print("No public servers are listed.")
        for x in rows:
            print(f'{x["id"]} | {x["name"]} | {x["players"]}/{x["max_players"]} | '
                  f'{"password" if x["protected"] else "open"} | {x["build"]}')
    elif a.cmd == "join-code":
        result = api(base + "/v1/join-code", "POST", {"code": a.code})
        endpoint = validate_endpoint(result.get("address"), result.get("game_port"), base, result.get("same_network") is True)
        print(f'Game: {clean_text(result.get("name", ""), 48)}')
        print("Join address:", endpoint)
        if isinstance(result.get("ticket"), str) and result["ticket"]:
            print("Join ticket:", clean_text(result["ticket"], 128))
            print("Put them in [Coop] JoinAddress and JoinTicket of DS2United.ini and start the game within 10 minutes")
            print("(or use the desktop browser, which does it for you).")
        else:
            print("Put it in [Coop] JoinAddress of DS2United.ini (or use the desktop browser, which does it for you).")
    elif a.cmd == "join":
        result = api(base + f"/v1/servers/{clean_text(a.server_id, 32)}/join", "POST", {"password": a.password})
        endpoint = validate_endpoint(result.get("address"), result.get("game_port"), base, result.get("same_network") is True)
        print("Join address:", endpoint)
        if isinstance(result.get("ticket"), str) and result["ticket"]:
            print("Join ticket:", clean_text(result["ticket"], 128))
            print("Put them in [Coop] JoinAddress and JoinTicket of DS2United.ini and start the game within 10 minutes")
            print("(or use the desktop browser, which does it for you).")
        else:
            print("Put it in [Coop] JoinAddress of DS2United.ini (or use the desktop browser, which does it for you).")
    else:
        info = api(base + "/v1/servers/register", "POST", {
            "name": a.name, "game_port": a.port, "build": a.build,
            "max_players": a.max_players, "password": a.password, "advertise_address": a.advertise,
            "listed": not a.unlisted, "lan_address": local_lan_address()})
        shown = {k: info.get(k) for k in ("id", "address", "game_port", "protected", "listed", "invite_code")}
        print("Registered:", json.dumps(shown, indent=2))
        if info.get("advertise_ignored"):
            print("Note: this directory ignores a host-supplied address and advertises the one it sees.")
        print("Keep this process running to refresh the listing. Ctrl+C unregisters it.")
        try:
            while True:
                time.sleep(25)
                api(base + f'/v1/servers/{info["id"]}/heartbeat', "POST",
                    {"token": info["token"], "players": 1})
        except KeyboardInterrupt:
            api(base + f'/v1/servers/{info["id"]}', "DELETE", headers={"X-Server-Token": info["token"]})
            print("\nUnregistered.")


if __name__ == "__main__":
    try:
        main()
    except Exception as e:
        print("Error:", e, file=sys.stderr)
        sys.exit(1)
