"""Match a crashing module (image size / timestamp) to a build, then name the function from its .map."""
import struct, sys, os, re


def pe_info(path):
    with open(path, "rb") as f:
        data = f.read(0x1000)
    if data[:2] != b"MZ":
        return None
    e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    if data[e_lfanew:e_lfanew + 4] != b"PE\0\0":
        return None
    machine, nsec = struct.unpack_from("<HH", data, e_lfanew + 4)
    tds = struct.unpack_from("<I", data, e_lfanew + 8)[0]
    sizeimg = struct.unpack_from("<I", data, e_lfanew + 24 + 56)[0]  # OptionalHeader.SizeOfImage
    return {"machine": machine, "nsec": nsec, "tds": tds, "sizeimg": sizeimg}


def map_lookup(map_path, rva):
    """MSVC .map 'Publics by Value' lines: seg:off  name  Rva+Base  lib:obj."""
    with open(map_path, "r", errors="replace") as f:
        text = f.read()
    m = re.search(r"Preferred load address is ([0-9A-Fa-f]+)", text)
    base = int(m.group(1), 16) if m else 0x10000000
    want = rva + base
    best = None
    pat = re.compile(r"^\s*([0-9A-Fa-f]{4}):([0-9A-Fa-f]{8})\s+(\S+)\s+([0-9A-Fa-f]{8})", re.M)
    for m in pat.finditer(text):
        name, addr = m.group(3), int(m.group(4), 16)
        if addr <= want and (best is None or addr > best[0]):
            best = (addr, name)
    return best


if __name__ == "__main__":
    want_size = int(sys.argv[1], 16)
    want_rva = int(sys.argv[2], 16)
    roots = sys.argv[3:] or ["build"]
    for root in roots:
        for dirpath, _dirs, files in os.walk(root):
            for fn in files:
                if fn.lower().endswith(".asi"):
                    p = os.path.join(dirpath, fn)
                    info = pe_info(p)
                    if info and info["sizeimg"] == want_size:
                        print(f"MATCH {p} sizeimg={want_size:X} tds={info['tds']:08X}")
                if fn.lower().endswith(".map"):
                    p = os.path.join(dirpath, fn)
                    hit = map_lookup(p, want_rva)
                    print(f"MAP   {p}: rva {want_rva:X} -> " + (f"{hit[1]} at {hit[0]:X} (+{want_rva - hit[0]:X})" if hit else "no symbol"))
