"""Save the running game's code (decrypted in memory) for analysis.

The code in deadspace2.exe is encrypted on disk (Steam DRM: .text has entropy 8.0); the game
decrypts it when it starts. Run this while Dead Space 2 is running (the main menu is enough):

    py -3 tools\\dump_pc_code.py

It reads the .text section of the running deadspace2.exe (read only: nothing in the game is
changed), checks that it is decrypted, and writes ds2_code.zip to the desktop, split into
ds2_code.zip.001, .002, ... when it is larger than 9.5 MB.
"""
import ctypes as c
import ctypes.wintypes as w
import math
import os
import struct
import subprocess
import sys
import zipfile
from collections import Counter
from pathlib import Path

BASE = 0x00400000
PART = int(9.5 * 1024 * 1024)

kernel = c.WinDLL("kernel32", use_last_error=True)
kernel.OpenProcess.argtypes = [w.DWORD, w.BOOL, w.DWORD]
kernel.OpenProcess.restype = w.HANDLE
kernel.ReadProcessMemory.argtypes = [w.HANDLE, c.c_void_p, c.c_void_p, c.c_size_t, c.POINTER(c.c_size_t)]
kernel.ReadProcessMemory.restype = w.BOOL
kernel.CloseHandle.argtypes = [w.HANDLE]


def game_pid():
    out = subprocess.run(["tasklist", "/fi", "imagename eq deadspace2.exe", "/fo", "csv", "/nh"],
                         capture_output=True, text=True).stdout
    for line in out.splitlines():
        cols = [x.strip('"') for x in line.split('","')]
        if cols and cols[0].lower() == "deadspace2.exe" and len(cols) > 1:
            return int(cols[1])
    return None


def read(handle, address, size):
    buf = c.create_string_buffer(size)
    done = c.c_size_t()
    if not kernel.ReadProcessMemory(handle, c.c_void_p(address), buf, size, c.byref(done)):
        return None
    return buf.raw[:done.value]


def entropy(data):
    counts = Counter(data)
    n = len(data)
    return -sum(v / n * math.log2(v / n) for v in counts.values()) if n else 0.0


def main():
    pid = game_pid()
    if not pid:
        print("Dead Space 2 is not running. Start it (the main menu is enough) and run this again.")
        return 1
    handle = kernel.OpenProcess(0x0010 | 0x0400, False, pid)   # VM_READ | QUERY_INFORMATION
    if not handle:
        print("Could not open the game's process (error %d). Run this as the same user as the game." % c.get_last_error())
        return 1
    try:
        header = read(handle, BASE, 0x1000)
        if not header or header[:2] != b"MZ":
            print("The game's image is not at 0x00400000; nothing was saved.")
            return 1
        pe = struct.unpack_from("<I", header, 0x3C)[0]
        sections = struct.unpack_from("<H", header, pe + 6)[0]
        optional = struct.unpack_from("<H", header, pe + 20)[0]
        text = None
        for i in range(sections):
            at = pe + 24 + optional + i * 40
            name = header[at:at + 8].rstrip(b"\0")
            vsize, va = struct.unpack_from("<II", header, at + 8)
            if name == b".text":
                text = (va, vsize)
        if not text:
            print("No .text section found; nothing was saved.")
            return 1
        va, size = text
        print("Reading .text: %08X, %.1f MB ..." % (BASE + va, size / 1048576))
        chunks, missing = [], 0
        for off in range(0, size, 0x10000):
            n = min(0x10000, size - off)
            data = read(handle, BASE + va + off, n)
            if data is None or len(data) != n:
                missing += 1
                data = b"\0" * n
            chunks.append(data)
        code = b"".join(chunks)
    finally:
        kernel.CloseHandle(handle)
    e = entropy(code[:4 << 20])
    print("Entropy %.2f (encrypted code is 8.0, decrypted code about 6), %d unreadable blocks" % (e, missing))
    if e > 7.5:
        print("The code still looks encrypted: wait until the main menu shows and run this again. Nothing was saved.")
        return 1
    desktop = Path(os.environ.get("USERPROFILE", ".")) / "Desktop"
    target = desktop / "ds2_code.zip"
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        z.writestr("ds2_text_%08X.bin" % (BASE + va), code)
    blob = target.read_bytes()
    if len(blob) <= PART:
        print("Saved %s (%.1f MB): send it." % (target, len(blob) / 1048576))
        return 0
    for i in range(0, len(blob), PART):
        part = desktop / ("ds2_code.zip.%03d" % (i // PART + 1))
        part.write_bytes(blob[i:i + PART])
        print("Saved", part)
    target.unlink()
    print("Send all the ds2_code.zip.### files.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
