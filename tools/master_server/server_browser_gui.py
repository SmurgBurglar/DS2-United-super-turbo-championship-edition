#!/usr/bin/env python3
"""Small desktop browser/host-registration helper for DS2 United.

This does not replace the game's UDP transport. Joining verifies the directory
password (or invite code) and writes the selected host's IPv4:port to
[Coop] JoinAddress. The directory's answers are untrusted: they are validated
before anything is written.
"""
from __future__ import annotations
import threading
import tkinter as tk
from tkinter import ttk, messagebox, simpledialog, filedialog
from pathlib import Path

from directory_common import (api, check_master_url, clean_text, describe_setup, find_game_ini,
                              load_settings, local_ip, nearby_dirs, read_ini_value, sanitize_listing,
                              local_lan_address, save_settings, set_join_address, udp_port_status, validate_endpoint)

APP_TITLE = "DS2 United Online"
DEFAULT_MASTER = "https://ds2-master.duckdns.org"


class HostDialog(tk.Toplevel):
    """One form for everything the host chooses (instead of a chain of prompts)."""

    def __init__(self, parent, name, build, listed):
        super().__init__(parent)
        self.title("Publish game")
        self.transient(parent)
        self.resizable(False, False)
        self.result = None
        self.name = tk.StringVar(value=name)
        self.password = tk.StringVar()
        self.listed = tk.BooleanVar(value=listed)
        self.build = tk.StringVar(value=build)
        self.advertise = tk.StringVar()
        f = ttk.Frame(self, padding=14)
        f.pack(fill="both", expand=True)
        rows = [("Server name", ttk.Entry(f, textvariable=self.name, width=36)),
                ("Password (optional)", ttk.Entry(f, textvariable=self.password, width=36, show="*")),
                ("Build label", ttk.Entry(f, textvariable=self.build, width=36))]
        for i, (label, widget) in enumerate(rows):
            ttk.Label(f, text=label).grid(row=i, column=0, sticky="w", pady=4)
            widget.grid(row=i, column=1, sticky="ew", padx=(10, 0), pady=4)
        ttk.Checkbutton(f, text="List publicly (untick for invite-code only: friends need the code to find you)",
                        variable=self.listed).grid(row=3, column=0, columnspan=2, sticky="w", pady=(8, 0))
        adv = ttk.LabelFrame(f, text="Advanced", padding=8)
        adv.grid(row=4, column=0, columnspan=2, sticky="ew", pady=(10, 0))
        ttk.Label(adv, text="IPv4 to advertise (private/VPN directories only; public ones use the address they see):",
                  wraplength=420).pack(anchor="w")
        ttk.Entry(adv, textvariable=self.advertise, width=24).pack(anchor="w", pady=(4, 0))
        buttons = ttk.Frame(f)
        buttons.grid(row=5, column=0, columnspan=2, sticky="e", pady=(14, 0))
        ttk.Button(buttons, text="Publish", command=self._ok).pack(side="left")
        ttk.Button(buttons, text="Cancel", command=self.destroy).pack(side="left", padx=(8, 0))
        self.bind("<Return>", lambda _e: self._ok())
        self.bind("<Escape>", lambda _e: self.destroy())
        self.grab_set()
        self.wait_window(self)

    def _ok(self):
        name, build = clean_text(self.name.get(), 48), clean_text(self.build.get(), 64)
        if not name or not build:
            messagebox.showerror("Publish game", "Enter a server name and a build label.", parent=self)
            return
        self.result = {"name": name, "build": build, "password": self.password.get(),
                       "listed": bool(self.listed.get()), "advertise": self.advertise.get().strip()}
        self.destroy()


class InviteDialog(tk.Toplevel):
    def __init__(self, parent, code, endpoint, listed, note):
        super().__init__(parent)
        self.title("Game published")
        self.transient(parent)
        self.resizable(False, False)
        f = ttk.Frame(self, padding=14)
        f.pack(fill="both", expand=True)
        ttk.Label(f, text="Your invite code", font=("TkDefaultFont", 10, "bold")).pack(anchor="w")
        row = ttk.Frame(f)
        row.pack(fill="x", pady=6)
        code_var = tk.StringVar(value=code)
        entry = ttk.Entry(row, textvariable=code_var, state="readonly", width=16, font=("Consolas", 16))
        entry.pack(side="left")

        def copy():
            self.clipboard_clear()
            self.clipboard_append(code)
            copy_button.config(text="Copied")
        copy_button = ttk.Button(row, text="Copy", command=copy)
        copy_button.pack(side="left", padx=(10, 0))
        ttk.Label(f, wraplength=440, justify="left", text=(
            "Send this code to friends: they choose Join with code… in this browser. "
            + ("The game is also in the public list." if listed else "The game is not in the public list; only the code finds it.")
            + f"\n\nAdvertised endpoint: {endpoint}\n\n"
            "Start Host Co-op in Dead Space 2 if you have not already. Anyone who joins learns this address, and your "
            "game accepts packets from any sender on its UDP ports. The host still needs reachable UDP ports or a "
            "shared VPN overlay; the directory is not a relay. Use Check my setup… if friends can't connect."
            + note)).pack(anchor="w", pady=(6, 0))
        ttk.Button(f, text="OK", command=self.destroy).pack(anchor="e", pady=(12, 0))
        self.bind("<Return>", lambda _e: self.destroy())
        self.grab_set()
        self.wait_window(self)


class App(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title(APP_TITLE)
        self.geometry("940x600")
        self.minsize(780, 500)
        self.host_info = None
        self.host_master = None
        self.heartbeat_stop = threading.Event()
        self.heartbeat_thread = None
        self.servers = {}
        self.prefs = load_settings()
        self.master_url = tk.StringVar(value=self.prefs.get("master_url") or DEFAULT_MASTER)
        self.status = tk.StringVar(value="Not connected")
        self.ini_path = tk.StringVar(value=self._initial_ini())
        self._build()
        self.protocol("WM_DELETE_WINDOW", self.close)

    def _initial_ini(self) -> str:
        saved = self.prefs.get("ini_path", "")
        if saved and Path(saved).is_file():
            return saved
        found = find_game_ini(extra_dirs=nearby_dirs())
        if found:
            self.status_hint = "Found your DS2United.ini automatically."
            return str(found)
        self.status_hint = "Could not find DS2United.ini automatically: choose it with Browse… (it lives in the game's plugins folder)."
        return ""

    def _build(self):
        outer = ttk.Frame(self, padding=12)
        outer.pack(fill="both", expand=True)
        top = ttk.Frame(outer); top.pack(fill="x")
        ttk.Label(top, text="Master server URL").pack(side="left")
        ttk.Entry(top, textvariable=self.master_url, width=42).pack(side="left", padx=(8, 12))
        ttk.Button(top, text="Refresh servers", command=self.refresh).pack(side="left")
        ttk.Label(outer, text="Game configuration (DS2United.ini)").pack(anchor="w", pady=(12, 2))
        cfg = ttk.Frame(outer); cfg.pack(fill="x")
        ttk.Entry(cfg, textvariable=self.ini_path).pack(side="left", fill="x", expand=True)
        ttk.Button(cfg, text="Browse…", command=self.pick_ini).pack(side="left", padx=(8, 0))
        ttk.Button(cfg, text="Find automatically", command=self.auto_ini).pack(side="left", padx=(8, 0))

        cols = ("name", "players", "mode", "difficulty", "protection", "build")
        self.table = ttk.Treeview(outer, columns=cols, show="headings", height=14)
        for c, title, width in [
            ("name", "Server", 260), ("players", "Players", 70),
            ("mode", "Game type", 100), ("difficulty", "Difficulty", 90),
            ("protection", "Password", 100), ("build", "Build", 260)]:
            self.table.heading(c, text=title)
            self.table.column(c, width=width, anchor="w")
        self.table.pack(fill="both", expand=True, pady=10)
        self.table.bind("<Double-1>", lambda _e: self.join_selected())

        actions = ttk.Frame(outer); actions.pack(fill="x")
        ttk.Button(actions, text="Host / publish game…", command=self.host_dialog).pack(side="left")
        ttk.Button(actions, text="Stop hosting", command=self.stop_host).pack(side="left", padx=8)
        ttk.Button(actions, text="Join selected…", command=self.join_selected).pack(side="left")
        ttk.Button(actions, text="Join with code…", command=self.join_with_code).pack(side="left", padx=8)
        ttk.Button(actions, text="Check my setup…", command=self.check_setup).pack(side="left")
        ttk.Label(outer, textvariable=self.status, relief="sunken", anchor="w").pack(fill="x", pady=(10, 0))
        ttk.Label(outer, text="Note: this browser lists sessions and sets JoinAddress. It does not relay gameplay traffic or bypass router NAT. "
                       "The password is checked by the directory only; the game itself does not enforce it. Only join hosts you trust.",
                  wraplength=900).pack(anchor="w", pady=(8, 0))
        hint = getattr(self, "status_hint", "")
        if hint:
            self.status.set(hint)

    # ---- small helpers
    def base(self):
        return check_master_url(self.master_url.get())

    def _save(self, **extra):
        self.prefs.update({"master_url": self.master_url.get().strip(), "ini_path": self.ini_path.get().strip()})
        self.prefs.update(extra)
        save_settings(self.prefs)

    def _ini(self) -> Path:
        ini = Path(self.ini_path.get())
        if not ini.is_file():
            raise RuntimeError("Select your game's DS2United.ini first (Browse… or Find automatically).")
        return ini

    def pick_ini(self):
        p = filedialog.askopenfilename(title="Select DS2United.ini",
            filetypes=[("DS2 United configuration", "DS2United.ini"), ("INI files", "*.ini"), ("All files", "*.*")])
        if p:
            self.ini_path.set(p)
            self._save()

    def auto_ini(self):
        found = find_game_ini(extra_dirs=nearby_dirs())
        if found:
            self.ini_path.set(str(found))
            self.status.set(f"Found {found}")
            self._save()
        else:
            messagebox.showinfo("Find automatically",
                "Could not find DS2United.ini in your Steam libraries.\n\n"
                "It is in the game's plugins folder (…\\Dead Space 2\\plugins\\DS2United.ini). Use Browse… to pick it.")

    # ---- browsing
    def refresh(self):
        try:
            rows = sanitize_listing(api(self.base() + "/v1/servers").get("servers", []))
            for item in self.table.get_children(): self.table.delete(item)
            self.servers.clear()
            for row in rows:
                sid = row["id"]; self.servers[sid] = row
                self.table.insert("", "end", iid=sid, values=(
                    row["name"], f'{row["players"]}/{row["max_players"]}',
                    row.get("mode", ""), row.get("difficulty", ""),
                    "Required" if row["protected"] else "Open", row["build"]))
            self.status.set(f"{len(rows)} server(s) listed" if rows else
                            "No public servers right now. Friends hosting privately will give you an invite code.")
            self._save()
        except Exception as exc:
            messagebox.showerror("Server browser", str(exc))
            self.status.set("Directory unavailable")

    # ---- hosting
    def host_dialog(self):
        try:
            ini = self._ini()
            base = self.base()
        except Exception as exc:
            messagebox.showerror("Host game", str(exc))
            return
        port = read_ini_value(ini, "Coop", "Port", "27015")
        try: port = int(port)
        except ValueError: port = 27015
        form = HostDialog(self, self.prefs.get("host_name", "My DS2 United game"),
                          self.prefs.get("build_label", "DS2United"), self.prefs.get("list_publicly", True))
        if not form.result: return
        r = form.result
        try:
            self.stop_host(silent=True)
            info = api(base + "/v1/servers/register", "POST", {
                "name": r["name"], "game_port": port, "build": r["build"], "max_players": 2,
                "password": r["password"], "advertise_address": r["advertise"], "listed": r["listed"],
                "lan_address": local_lan_address()})
            self.host_info = info
            self.host_master = base
            self.heartbeat_stop.clear()
            self.heartbeat_thread = threading.Thread(target=self._heartbeat, daemon=True)
            self.heartbeat_thread.start()
            code = clean_text(info.get("invite_code", ""), 16)
            self.status.set(f'Hosting at {info["address"]}:{info["game_port"]}  -  invite code {code}')
            self._save(host_name=r["name"], build_label=r["build"], list_publicly=r["listed"])
            note = ("\n\nThis directory ignored the address you typed and advertises the one it sees."
                    if info.get("advertise_ignored") else "")
            InviteDialog(self, code, f'{info["address"]}:{info["game_port"]}', r["listed"], note)
            self.refresh()
        except Exception as exc:
            messagebox.showerror("Host game", str(exc))

    def _heartbeat(self):
        while not self.heartbeat_stop.wait(25):
            info = self.host_info
            if not info: return
            try:
                api(self.host_master + f'/v1/servers/{info["id"]}/heartbeat', "POST",
                    {"token": info["token"], "players": 1})
            except Exception:
                self.after(0, lambda: self.status.set("Hosting listing: heartbeat failed; check directory connection"))

    def stop_host(self, silent=False):
        info = self.host_info
        if not info:
            if not silent: self.status.set("Not currently publishing a game")
            return
        self.heartbeat_stop.set()
        self.host_info = None
        master = self.host_master or self.base()
        self.host_master = None
        try:
            api(master + f'/v1/servers/{info["id"]}', "DELETE",
                headers={"X-Server-Token": info["token"]})
            self.status.set("Server listing removed")
            if not silent: self.refresh()
        except Exception as exc:
            if not silent: messagebox.showerror("Stop hosting", str(exc))

    # ---- joining
    def _finish_join(self, result, label, base):
        ini = self._ini()
        endpoint = validate_endpoint(result.get("address"), result.get("game_port"), base, result.get("same_network") is True)
        if not messagebox.askyesno("Join game",
                f'Set JoinAddress to {endpoint} for "{label}"?\n\n'
                "Joining connects your game to that host's machine and shares your IP address with it. "
                "Only continue if you trust the host."):
            return
        ticket = result.get("ticket") if isinstance(result.get("ticket"), str) else ""
        set_join_address(ini, endpoint, ticket)
        self._save()
        messagebox.showinfo("Ready to join",
            f"JoinAddress has been set to:\n{endpoint}\n\n"
            "(Your INI was backed up once as DS2United.ini.before-online-join.bak.)\n"
            "Start Dead Space 2 and choose Join Co-op on the multiplayer screen"
            + (" within 10 minutes: the host's join ticket expires after that (join again here for a new one)." if ticket else "."))
        self.status.set(f"Join address saved: {endpoint}")

    def join_selected(self):
        selected = self.table.selection()
        if not selected:
            messagebox.showinfo("Join game", "Select a server first (or use Join with code…).")
            return
        row = self.servers.get(selected[0])
        if not row: return
        password = ""
        if row["protected"]:
            password = simpledialog.askstring("Server password", f'Password for "{row["name"]}":',
                                               show="*", parent=self)
            if password is None: return
        try:
            base = self.base()
            self._ini()
            result = api(base + f'/v1/servers/{row["id"]}/join', "POST", {"password": password})
            self._finish_join(result, row["name"], base)
        except Exception as exc:
            messagebox.showerror("Join game", str(exc))

    def join_with_code(self):
        code = simpledialog.askstring("Join with invite code",
                                      "Invite code from the host (for example K7QM-4TXD):", parent=self)
        if not code: return
        try:
            base = self.base()
            self._ini()
            result = api(base + "/v1/join-code", "POST", {"code": code.strip()})
            self._finish_join(result, clean_text(result.get("name", "that game"), 48), base)
        except Exception as exc:
            messagebox.showerror("Join with code", str(exc).replace("code_not_found", "That code was not found. Check it with the host, and that they are still hosting."))

    # ---- diagnostics
    def check_setup(self):
        try:
            base = self.base()
            visible = str(api(base + "/v1/whoami").get("address", ""))
            port = 27015
            try:
                port = int(read_ini_value(Path(self.ini_path.get()), "Coop", "Port", "27015"))
            except (ValueError, OSError):
                pass
            text = describe_setup(visible, local_ip(), udp_port_status([port, port + 1000, port + 2000]))
            messagebox.showinfo("Check my setup", text)
        except Exception as exc:
            messagebox.showerror("Check my setup", str(exc))

    def close(self):
        self._save()
        self.stop_host(silent=True)
        self.destroy()


if __name__ == "__main__":
    App().mainloop()
