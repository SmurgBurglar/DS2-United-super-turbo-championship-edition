"""List every module in a minidump and say which one holds the faulting address."""
import sys, os
sys.path.insert(0, os.path.dirname(__file__))
from dmpinfo import read_dump, find_mod

d = read_dump(sys.argv[1])
print("modules:", len(d["mods"]))
for m in sorted(d["mods"], key=lambda x: x["base"]):
    print(f"{m['base']:08X}-{m['base'] + m['size']:08X}  {m['name']}")
addr = d["exc"]["addr"] if d["exc"] else None
print("fault", hex(addr) if addr else "-", "->", find_mod(d, addr))
