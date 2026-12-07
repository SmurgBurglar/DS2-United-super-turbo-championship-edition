"""Read a Windows minidump without a debugger: exception, faulting module/RVA, stack scan."""
import struct, sys

STREAM_NAMES = {3: "ThreadList", 4: "ModuleList", 6: "Exception", 7: "SystemInfo",
                15: "MemoryList", 16: "MemoryInfoList"}


def _str_at(data, rva):
    if rva + 4 > len(data):
        return None
    nl = struct.unpack_from("<I", data, rva)[0]
    if not (2 < nl < 200) or nl % 2:
        return None
    try:
        s = data[rva + 4:rva + 4 + nl].decode("utf-16-le")
    except Exception:
        return None
    if not all(31 <= ord(c) < 128 for c in s):
        return None
    return s


def _is_module_path(s):
    return s is not None and "\\" in s and s.lower().endswith((".dll", ".exe", ".asi", ".sys"))


def _detect_stride(data, rva, n):
    """Crash reporters differ on record size; pick the stride where most records look sane."""
    best, best_good = 96, -1
    for stride in (92, 96, 100, 104, 108, 112, 120, 128):
        good = 0
        for i in range(n):
            off = rva + 4 + i * stride
            if off + 24 > len(data):
                break
            # MINIDUMP_MODULE: Base u64, SizeOfImage u32, CheckSum u32, TimeDateStamp u32, NameRva u32
            base, img = struct.unpack_from("<QI", data, off)
            name = struct.unpack_from("<I", data, off + 20)[0]
            if base < 0x80000000 and 0xFFF < img < 0x20000000 and _str_at(data, name):
                good += 1
        if good > best_good:
            best, best_good = stride, good
    return best


def read_dump(path):
    data = open(path, "rb").read()
    sig, ver, nstreams, dir_rva = struct.unpack_from("<4sIII", data, 0)
    assert sig == b"MDMP", f"{path}: not a minidump ({sig!r})"
    streams = {}
    for i in range(nstreams):
        t, size, rva = struct.unpack_from("<III", data, dir_rva + i * 12)
        if t:
            streams.setdefault(t, (size, rva))

    # modules: BaseOfDll u64, SizeOfImage u32, CheckSum u32, TimeDateStamp u32, NameRVA u32, ...
    mods = []
    if 4 in streams:
        size, rva = streams[4]
        n = struct.unpack_from("<I", data, rva)[0]
        stride = _detect_stride(data, rva, n)
        for i in range(n):
            off = rva + 4 + i * stride
            base, imgsize, chk, tds, namerva = struct.unpack_from("<QIIII", data, off)
            name = _str_at(data, namerva) or f"<module {i}>"
            mods.append({"base": base, "size": imgsize, "chk": chk, "tds": tds, "name": name})

    # exception stream
    exc = None
    if 6 in streams:
        size, rva = streams[6]
        tid, _pad = struct.unpack_from("<II", data, rva)
        (code, flags, rec, addr, nparams) = struct.unpack_from("<IIQQI", data, rva + 8)
        params = [struct.unpack_from("<Q", data, rva + 32 + i * 8)[0] for i in range(min(nparams, 15))]
        exc = {"tid": tid, "code": code, "flags": flags, "addr": addr, "params": params}

    # threads: ThreadId u32 x4, Teb u64, Stack(MemoryDescriptor), Context(LocationData)
    threads = []
    if 3 in streams:
        size, rva = streams[3]
        n = struct.unpack_from("<I", data, rva)[0]
        for i in range(n):
            off = rva + 4 + i * 48
            tid, susp, pcls, prio = struct.unpack_from("<IIII", data, off)
            teb = struct.unpack_from("<Q", data, off + 16)[0]
            # Stack: StartOfMemoryRange u64, then LocationData {Size u32, Rva u32}; same for ThreadContext.
            sstart = struct.unpack_from("<Q", data, off + 24)[0]
            ssize, srva = struct.unpack_from("<II", data, off + 32)
            csize, crva = struct.unpack_from("<II", data, off + 40)
            threads.append({"tid": tid, "stack_start": sstart, "stack_rva": srva,
                            "stack_size": ssize, "ctx_rva": crva, "ctx_size": csize})

    # memory ranges so we can read stack bytes by address
    ranges = []
    if 15 in streams:
        size, rva = streams[15]
        n = struct.unpack_from("<I", data, rva)[0]
        for i in range(n):
            start, dsize, drva = struct.unpack_from("<QII", data, rva + 4 + i * 16)
            ranges.append((start, start + dsize, drva))

    return {"streams": streams, "mods": mods, "exc": exc, "threads": threads, "ranges": ranges, "data": data}


def read_at(d, addr, n):
    for lo, hi, rva in d["ranges"]:
        if lo <= addr and addr + n <= hi:
            return d["data"][rva + (addr - lo): rva + (addr - lo) + n]
    return None


def find_mod(d, addr):
    """Highest-based module containing addr; a zero-based record is not a real mapping."""
    best = None
    for m in d["mods"]:
        if m["base"] and m["base"] <= addr < m["base"] + m["size"]:
            if best is None or m["base"] > best["base"]:
                best = m
    return best


def main(path, want_modules=()):
    d = read_dump(path)
    print(f"== {path}")
    e = d["exc"]
    if not e:
        print("no exception stream (process killed / heap corruption report?)")
    else:
        m = find_mod(d, e["addr"])
        desc = {0xC0000005: "ACCESS_VIOLATION", 0xC0000094: "INT_DIVIDE_BY_ZERO",
                0xC0000096: "PRIV_INSTRUCTION", 0xC00000FD: "STACK_OVERFLOW",
                0xC0000374: "HEAP_CORRUPTION", 0x80000003: "BREAKPOINT"}.get(e["code"], "?")
        print(f"exception {e['code']:08X} ({desc}) thread {e['tid']}")
        if m:
            print(f"faulting address {e['addr']:08X} in {m['name'].split(chr(92))[-1]} "
                  f"base {m['base']:08X} size {m['size']:06X} -> RVA {e['addr'] - m['base']:06X}")
        else:
            print(f"faulting address {e['addr']:08X} is NOT in any loaded module (jumped to garbage?)")
        for i, p in enumerate(e["params"]):
            pm = find_mod(d, p)
            tag = f"  [{pm['name'].split(chr(92))[-1]} +{p - pm['base']:06X}]" if pm else ""
            print(f"  param{i}: {p:08X}{tag}")

    interesting = [m for m in d["mods"] if any(w.lower() in m["name"].lower() for w in want_modules)] or d["mods"][:3]
    print("-- modules of interest --")
    for m in interesting:
        print(f"  {m['base']:08X}-{m['base'] + m['size']:08X} chk={m['chk']:08X} tds={m['tds']:08X} "
              f"{m['name'].split(chr(92))[-1]}")

    # stack scan: any dword that lands inside a module of interest is a plausible return address
    targets = [(m["base"], m["base"] + m["size"], m["name"].split(chr(92))[-1]) for m in interesting]
    print("-- code addresses found on each thread's stack --")
    for t in d["threads"]:
        blob = read_at(d, t["stack_start"], min(t["stack_size"], 0x40000))
        if not blob:
            continue
        hits = []
        for off in range(0, len(blob) - 3, 4):
            v = struct.unpack_from("<I", blob, off)[0]
            for lo, hi, nm in targets:
                if lo <= v < hi:
                    hits.append((off, v, nm))
        label = "EXC THREAD" if e and t["tid"] == e["tid"] else ""
        print(f" thread {t['tid']} {label}: stack {t['stack_start']:08X}+{min(t['stack_size'], 0x40000):X} "
              f"-> {len(hits)} code hits")
        if e and t["tid"] == e["tid"]:
            seen = set()
            for off, v, nm in hits[:80]:
                key = (v - find_mod(d, v)["base"])
                if key in seen:
                    continue
                seen.add(key)
                print(f"   +{off:04X}  {v:08X}  {nm}+{key:06X}")


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    want = ["DS2United", "deadspace2"]
    for p in args:
        main(p, want)
