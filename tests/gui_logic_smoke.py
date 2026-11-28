"""Logic-level smoke test of server_browser_gui.App with a stub tkinter (no display needed).
Run: py -3 tests/gui_logic_smoke.py"""
import sys, types, tempfile, threading, os, json
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "master_server"))
os.environ["APPDATA"] = tempfile.mkdtemp()

class W:
    def __init__(self, *a, **k): pass
    def __getattr__(self, n): return lambda *a, **k: W()
class Var:
    def __init__(self, value=None, **k): self.v = value
    def get(self): return self.v
    def set(self, v): self.v = v
class Tree(W):
    def __init__(self, *a, **k): self.rows = {}; self.sel = ()
    def insert(self, parent, where, iid=None, values=None): self.rows[iid] = values
    def delete(self, i): self.rows.pop(i, None)
    def get_children(self): return list(self.rows)
    def selection(self): return self.sel
tk = types.ModuleType("tkinter"); ttk = types.ModuleType("tkinter.ttk")
for n in ("Tk", "Toplevel"): setattr(tk, n, type(n, (W,), {}))
tk.StringVar = Var; tk.BooleanVar = Var
for n in ("Frame", "Label", "Entry", "Button", "LabelFrame", "Checkbutton"): setattr(ttk, n, type(n, (W,), {}))
ttk.Treeview = Tree
mb = types.ModuleType("tkinter.messagebox"); sd = types.ModuleType("tkinter.simpledialog"); fd = types.ModuleType("tkinter.filedialog")
log = []
mb.showinfo = lambda t, m, **k: log.append(("info", t, m))
mb.showerror = lambda t, m, **k: log.append(("error", t, m))
mb.askyesno = lambda t, m, **k: True
sd.askstring = lambda *a, **k: ANSWER[0]
fd.askopenfilename = lambda **k: ""
tk.ttk, tk.messagebox, tk.simpledialog, tk.filedialog = ttk, mb, sd, fd
sys.modules.update({"tkinter": tk, "tkinter.ttk": ttk, "tkinter.messagebox": mb, "tkinter.simpledialog": sd, "tkinter.filedialog": fd})
ANSWER = [None]

import master_server as ms
import server_browser_gui as g
srv = ms.make_server("127.0.0.1", 0, ms.Settings(allow_private=True))
threading.Thread(target=srv.serve_forever, daemon=True).start()
url = f"http://127.0.0.1:{srv.server_address[1]}"

tmp = Path(tempfile.mkdtemp()); ini = tmp / "DS2United.ini"
ini.write_bytes(b"[Coop]\r\nPort=27015\r\nJoinAddress=\r\n")
app = g.App()
app.master_url.set(url); app.ini_path.set(str(ini))
from directory_common import api

pub = api(url + "/v1/servers/register", "POST", {"name": "Public", "game_port": 27015, "build": "b"})
priv = api(url + "/v1/servers/register", "POST", {"name": "Private", "game_port": 28000, "build": "b", "listed": False})
app.refresh()
assert len(app.table.rows) == 1 and "Public" in list(app.table.rows.values())[0], app.table.rows

app.check_setup()
assert log[-1][0] == "info" and "The directory sees you as: 127.0.0.1" in log[-1][2], log[-1]

ANSWER[0] = priv["invite_code"].lower().replace("-", " ")
app.join_with_code()
assert ini.read_bytes() == b"[Coop]\r\nPort=27015\r\nJoinAddress=127.0.0.1:28000\r\n", ini.read_bytes()

ANSWER[0] = "AAAA-BBBB"; app.join_with_code()
assert log[-1][0] == "error" and "not found" in log[-1][2], log[-1]

app.table.sel = (pub["id"],); app.join_selected()
assert b"JoinAddress=127.0.0.1:27015" in ini.read_bytes()

saved = json.loads((Path(os.environ["APPDATA"]) / "DS2UnitedOnline" / "settings.json").read_text())
assert saved["master_url"] == url and "password" not in json.dumps(saved) and priv["invite_code"] not in json.dumps(saved), saved
srv.shutdown()
print("gui logic smoke ok")
