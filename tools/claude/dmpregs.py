"""Registers + stack walk for the faulting thread of a minidump (x86)."""
import struct, sys, os
sys.path.insert(0, os.path.dirname(__file__))
from dmpinfo import read_dump, find_mod, read_at

NAMES = ["Eax", "Ecx", "Edx", "Ebx", "Esp", "Ebp", "Esi", "Edi"]


def main(path):
    d = read_dump(path)
    e = d["exc"]
    print(f"== {path}")
    exc_thread = None
    for t in d["threads"]:
        if e and t["tid"] == e["tid"]:
            exc_thread = t
    if not exc_thread:
        print("exception thread not found"); return
    ctx = d["data"][exc_thread["ctx_rva"]: exc_thread["ctx_rva"] + exc_thread["ctx_size"]]
    # Locate Eip by matching the exception address; registers are laid out Eax..Edi then Eip.
    # Prefer a candidate whose Esp lands inside this thread's recorded stack range.
    lo, hi = exc_thread["stack_start"], exc_thread["stack_start"] + exc_thread["stack_size"]
    want = e["addr"] & 0xFFFFFFFF if e else 0
    cands = [off for off in range(0, len(ctx) - 4) if struct.unpack_from("<I", ctx, off)[0] == want]
    good = [o for o in cands if lo <= struct.unpack_from("<I", ctx, o - 0x10)[0] < hi]
    eip_off = (good or cands or [None])[0]
    print(f"context {exc_thread['ctx_size']} bytes, flags={struct.unpack_from('<I', ctx, 0)[0]:08X}, "
          f"stack {lo:08X}+{exc_thread['stack_size']:X}; EIP candidates {[hex(c) for c in cands]}")
    if eip_off is None:
        return
    regs = {}
    for i, n in enumerate(NAMES):
        regs[n] = struct.unpack_from("<I", ctx, eip_off - 0x20 + i * 4)[0]
    regs["Eip"] = e["addr"] & 0xFFFFFFFF
    regs["EFlags"] = struct.unpack_from("<I", ctx, eip_off + 8)[0]
    print(" ".join(f"{n}={regs[n]:08X}" for n in ["Eax", "Ebx", "Ecx", "Edx", "Esi", "Edi", "Ebp", "Esp", "Eip"]))

    # stack walk: follow EBP chain, fall back to scanning ESP upward
    esp, ebp = regs["Esp"], regs["Ebp"]
    print(f"-- stack near ESP {esp:08X} --")
    seen = 0
    for off in range(0, min(exc_thread["stack_size"], 0x2000), 4):
        b = read_at(d, esp + off, 4)
        v = struct.unpack_from("<I", b)[0] if b else 0
        m = find_mod(d, v)
        if m and m["name"].lower().endswith(("ds2united.asi", "deadspace2.exe")):
            print(f"   ESP+{off:04X} {v:08X} -> {m['name'].split(chr(92))[-1]}+{v - m['base']:06X}")
            seen += 1
            if seen > 40:
                break
    print("-- EBP chain --")
    cur = ebp
    for i in range(30):
        b = read_at(d, cur, 8)
        if not b or cur == 0:
            print(f"   frame {i}: stopped at {cur:08X}"); break
        nxt, ret = struct.unpack("<II", b)
        m = find_mod(d, ret)
        tag = f"{m['name'].split(chr(92))[-1]}+{ret - m['base']:06X}" if m else "?"
        print(f"   frame {i}: ebp={cur:08X} ret={ret:08X} [{tag}]")
        if nxt <= cur or nxt > 0x80000000:
            break
        cur = nxt


if __name__ == "__main__":
    for p in sys.argv[1:]:
        main(p)
