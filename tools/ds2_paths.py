"""Dead Space 2 install paths shared by the offline tools.

Set DS2_GAME_DIR to point the tools at another install, and DS2_MODDING_TOOLS to
use another copy of ds2str.py and the other stream tools (they ship in this folder).
"""
import os
from pathlib import Path

# Without DS2_GAME_DIR: the first of the usual Steam places that holds deadspace2.exe (this fork:
# the game also sits at C:/steam), else the first one as before.
_CANDIDATES = [
    Path("D:/SteamLibrary/steamapps/common/Dead Space 2"),
    Path("C:/steam/steamapps/common/Dead Space 2"),
    Path("C:/Program Files (x86)/Steam/steamapps/common/Dead Space 2"),
]
GAME_DIR = Path(os.environ.get("DS2_GAME_DIR") or next((c for c in _CANDIDATES if (c / "deadspace2.exe").is_file()), _CANDIDATES[0]))
MODDING_TOOLS = Path(os.environ.get("DS2_MODDING_TOOLS") or Path(__file__).resolve().parent)
WORK = GAME_DIR / "work"
