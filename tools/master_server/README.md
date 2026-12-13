# DS2 United online directory and desktop browser

The master directory is a standalone Python 3.10+ service (standard library only).
The desktop browser is a Tkinter application. They share `directory_common.py`.

## What the directory does and does not do

It lists games, checks a join password and hands out join tickets. It does not relay gameplay
traffic or provide NAT traversal (the in-game host opens its router ports by UPnP, see below).

**Join tickets.** After a successful join (`POST /servers/<id>/join` or `POST /join-code`) the
answer carries `ticket`:

    v1.<listing id>.<issued unix s>.<nonce>.<joiner IPv4>.<mac>

`mac` is the first 32 hex digits of HMAC-SHA256 over everything before it, keyed with the
listing's token (only the directory and the host know it). The host's game
(`src/coop_ticket.h`, `[Browser] RequireTicket=1`) lets a joiner into its lobby and data channel
only with a ticket for its own listing, from the address the ticket names, issued within 10
minutes. A ticket bound to `127.x` (a directory on the joiner's own PC) is taken from any
address. So the password is enforced by the host too: someone who learns the host's address
cannot join a published game without going through the directory. The game's TNL port itself
still receives packets from anyone; only seated partners are played with.

**Players behind the host's own router.** A host may send `lan_address` (its RFC 1918 address;
the in-game browser and the desktop tools do) with its registration. A joiner whose public
address is the host's own is answered with that LAN address and `"same_network": true` instead
of the public one, because most home routers cannot send traffic to their own public address back
inside (NAT loopback). Nobody else is ever shown the LAN address, and the public listing never
carries it. The joiner's ticket is still bound to the shared public address; the host's game
accepts it from a home-network address (10/8, 172.16/12, 192.168/16) when that public address is
its own. The browsers take a private address from a public directory only with that mark, and
only an RFC 1918 one.

**Version check.** A join may send `build` (the in-game browser sends
`DS2 United <version> #<plugin id><randomizer id>`). When both the listing's and the joiner's
labels carry a `#` id and they differ, the directory answers `409 {"error":"version_mismatch",
"build":"<host's label>"}` before the password is checked. Free-text labels (the desktop
browser's) are never compared. The game's lobby refuses mismatched builds on its own as well.

Joining a game connects your copy of Dead Space 2 to the host's PC and shows the host your IP
address. The co-op protocol was built for known partners; only join hosts you trust. Hosts need
UDP ports `[Coop] Port`, +1000 and +2000 reachable, so prefer a VPN overlay
(Tailscale/ZeroTier/Hamachi) to opening ports to the whole internet.

## Start the directory

Local test (loopback only, accepts LAN/loopback addresses):

```bat
py -3 master_server.py --allow-private-addresses
```

(`run_master_server.cmd` does the same.)

LAN directory (every PC on your network can reach it; `run_master_server_lan.cmd` does this):

```bat
py -3 master_server.py --host 0.0.0.0 --allow-private-addresses
```

Players then set `[Browser] MasterUrl=http://<this PC's LAN IP>:8787`. Allow TCP 8787 through the
Windows firewall on the directory's PC (Windows asks the first time; answer for private networks).

Private directory for friends on a VPN or LAN:

```bat
py -3 master_server.py --host <your-vpn-or-lan-ip> --allow-private-addresses --allow-advertise
```

Public directory: run it on loopback and put a TLS reverse proxy in front.

```
py -3 master_server.py --host 127.0.0.1 --port 8787 --trust-proxy
```

The proxy must terminate HTTPS, forward to `127.0.0.1:8787`, and append the real client address
to `X-Forwarded-For` (for example nginx `proxy_set_header X-Forwarded-For $remote_addr;`, which
replaces any value the client sent). `--trust-proxy` uses the last entry, so it is only safe when
clients cannot reach the directory port directly. Players enter the `https://` URL in the browser.
The directory itself speaks plain HTTP and will say so at start-up.

| Flag | Default | Meaning |
| --- | --- | --- |
| `--host` | `127.0.0.1` | Interface to listen on. |
| `--allow-private-addresses` | off | Accept loopback/LAN/CGNAT/VPN addresses. Off for public directories: a host must be publicly routable. |
| `--allow-advertise` | off | Honour a host-supplied address. Off: the address is the one the directory sees. Turn on only for private/trusted directories (VPN IPs). |
| `--trust-proxy` | off | Use the last `X-Forwarded-For` entry as the client address. |
| `--max-connections` | 128 | Open connections before new ones are dropped. |
| `--latest-version` | (none) | The newest DS2 United release, e.g. `0.1.3`. Games of an older version show an update notice at start (`GET /v1/version`, `[Browser] CheckForUpdates`). |
| `--download-url` | (none) | An `https://` address shown in that notice (never opened by the game). Needs `--latest-version`. |

Built-in protections: the public listing carries no addresses (the join endpoint returns the
host's `IPv4:port` only after the password check); 3 listings per IP; per-IP rate limits on list,
register, heartbeat, join and delete; 5 wrong passwords per server per IP per 10 minutes; 10 s
socket timeouts; password hashing outside the global lock with at most 4 hashes at once;
control characters stripped from names and builds; IPv4 only. Listings live in memory and expire
after 90 s without a heartbeat. The directory logs client IP addresses to the console (and
stores them in memory for the listing cap); if you run a public one, tell your users and follow
your local privacy rules.

## Invite codes, unlisted games and setup help

- Every published game gets an 8-character **invite code** (for example `K7QM-4TXD`; no
  look-alike characters). The host sends it to friends, who choose **Join with code…**. The code
  admits without the server password, so treat it like the password. Codes expire with the
  listing, and wrong guesses are limited to 10 per IP per 10 minutes.
- Untick **List publicly** to publish an **unlisted** game: it is hidden from the public list and
  can only be joined by code. This is the better default for playing with friends.
- **Check my setup…** shows the address the directory sees for you, whether you look to be behind
  a router, on CGNAT or on a VPN overlay, and whether the three UDP ports are free on this PC. It
  cannot prove the ports are reachable from the internet; a friend joining is the real test.
- The browser finds `DS2United.ini` in your Steam libraries (or next to the tool) and remembers
  the directory URL, INI path and host choices in `%APPDATA%\DS2UnitedOnline\settings.json`.
  Passwords and invite codes are never stored.
- CLI: `directory_client.py host --unlisted ...` and `directory_client.py join-code CODE`.

## Open the desktop browser

Run `DS2United_Online.cmd` or `py -3 server_browser_gui.py`, set **Master server URL**, and
select your game's `DS2United.ini`. Plain `http://` is accepted only for localhost and
private-network addresses; everything else must be `https://`. Redirects are not followed.

## In-game browser

The game has its own browser (`src/runtime_coop_browser.inc`, `[Browser]` in `DS2United.ini`),
drawn on the debug menu's panel. Its key is the key left of 1 (`[Browser] Key=192`). It needs
no Python on the players' PCs.

- **HOST** tab, last row: the directory's address (`[Browser] MasterUrl`, default
  `https://ds2-master.duckdns.org`, the DS2 United directory; `http://127.0.0.1:8787` is the one
  `run_master_server.cmd` starts on the same PC). Typed in the game, it
  is kept in `DS2Profile.ini`. The same URL rules apply as here: `https://`, or `http://` for
  localhost and LAN/VPN addresses only.
- **SERVERS**: the public list, refreshed on open, every 15 s and on R. Space or a click twice
  on a game joins it from the main menu: the directory is asked for the address (with the
  password for a protected game), the answer is validated as `validate_endpoint` does, and the
  game says hello to the host like **join co-op** does. The address is used for this game start
  only; `DS2United.ini` is never written. Games of another DS2 United version are greyed out.
- **JOIN CODE**: a friend's invite code (listed and unlisted games).
- **HOST**: publish while you host (pick **host co-op** or start a story game). Name, password
  (never stored), public or unlisted (the default), and the invite code (Space copies it).
  The game sends the heartbeats with its player count, so nothing else needs to stay open.
  Quitting the game drops the listing within 90 s. The build label is
  `DS2 United <version> #<plugin id><randomizer id>` (the link times of both halves).
- **Join tickets** row: `[Browser] RequireTicket` (default on), see above.
- **Router ports** row: `[Browser] OpenRouterPorts` (default on). While published, the game asks
  the router (Windows' UPnP NAT service, `src/runtime_coop_upnp.inc`) to forward UDP
  `[Coop] Port`, +1000 and +2000 to this PC, and removes them when it stops publishing. The row
  shows what the router answered. A game that crashes while published leaves the forwards until
  the next publish and stop, or a router restart.

Requests run on a thread of their own (WinHTTP, TLS 1.2+, no redirects, answers capped at
1 MiB). Every answer goes through `src/coop_browser.h` before it is shown or used.
`scripts\build_browser_tests.cmd` runs its unit tests and `tests/browser_live_check.py`, which
checks the parser against a real `master_server.py` on loopback, and the same for the
Online Games page (`tests/coop_browser_menu_tests.cpp`, `tests/browser_menu_live_check.py`).

### Online Games page (0.1.3.407)

The same list is also in the game's own menus: **Options > Extra > Online Games**, drawn in
the settings list that the Extra pages use, so it works with the keyboard and the pad like
the other settings rows.

- **Refresh** (top row): how the list stands ("3 games, 4 s ago", "Loading...",
  "Failed: ...") or, for a few seconds, how the last join went. Enter or A on it refreshes,
  and so does X (key or pad) anywhere on the page; it also refreshes when it opens and every 15 s.
- One row for each game (up to 20): the name, with "(password)" when it has one, and
  "2/4 players, Survival, Zealot" beside it. A full game shows "Full 4/4", a game of another
  DS2 United version "Other version"; neither can be joined. After a refresh the cursor stays
  on the game it was on.
- Enter or A on a game joins it from the main menu, as the overlay's SERVERS tab does. A game
  with a password opens the overlay on that game's password box, since the settings list
  cannot take typing.
- **N more games**: the overlay, for a list longer than the page.
- **Join With Invite Code**: the overlay's JOIN CODE box.

Game type and difficulty come from the host: its game sends them with its registration and
heartbeats (`mode`: Lobby, Story, Versus, Survival, Mercenaries, Objective, Zone;
`difficulty`: Casual to Hard Core, none in the main menu). The directory stores and lists
them (`mode` up to 20 characters, `difficulty` up to 16). An older directory or an older
host's game leaves them out, and the row then shows the players only. The public directory
needs this `master_server.py` for them to show.

## Host a game

1. Start Dead Space 2 and choose **Host Co-op**.
2. Open the browser, select `DS2United.ini`, choose **Host / publish game**, and enter a name,
   optional password and build label. The port comes from `[Coop] Port`. Keep the browser open;
   it sends heartbeats. **Stop hosting** (or closing the browser) removes the listing.
3. A public directory advertises the address it sees. A VPN session needs a private directory
   started with `--allow-advertise` so you can enter your VPN IPv4.

## Join a game

1. Select your own `DS2United.ini`, refresh, pick a server, **Join selected**.
2. Enter the password if asked. The browser validates the directory's answer (a real IPv4 and
   port; a public directory may not return private addresses), asks you to confirm, backs up your
   INI once as `DS2United.ini.before-online-join.bak`, and writes `[Coop] JoinAddress`
   atomically. Start the game and choose **Join Co-op**.

## Tests

`py -3 -m unittest tests.test_master_server` from the repository root, and
`py -3 tests/gui_logic_smoke.py` for the window logic (uses a stub Tk, no display needed).
