# Disassembler for deadspace2.exe (needs: pip install capstone pefile).
# The exe is the user's own game file and is NOT in the repository: point DS2_EXE at a copy.
# Usage: DS2_EXE=/path/deadspace2.exe python3 -c "import sys; sys.path.append('tools/claude'); from ds2dis import *; dis(0x6A04A0, 40)"
# Addresses are VAs (image base 0x400000); the source's *Rva constants are VA - 0x400000.
import capstone, struct, re, os, pefile
pe = pefile.PE(os.environ["DS2_EXE"], fast_load=True)
text = next(s for s in pe.sections if s.Name.rstrip(b"\0") == b".text")
CB = 0x400000 + text.VirtualAddress
CODE = text.get_data()
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
def code(va, n): o = va - CB; return CODE[o:o + n]
def rdata(va, n): return pe.get_data(va - 0x400000, n)
def dw(va):
    if CB <= va < CB + len(CODE): return struct.unpack('<I', code(va, 4))[0]
    return struct.unpack('<I', rdata(va, 4))[0]
def dis(va, count=80, stop_ret=True, out=True):
    lines = []
    for i in md.disasm(code(va, count * 12), va):
        lines.append(i)
        if out: print('%08X  %-8s %s' % (i.address, i.mnemonic, i.op_str))
        if len(lines) >= count or (stop_ret and i.mnemonic in ('ret', 'retn')): break
    return lines
def find(pattern):
    return [CB + m.start() for m in re.finditer(pattern, CODE, re.S)]
