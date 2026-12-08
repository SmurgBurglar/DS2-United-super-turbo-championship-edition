"""Build the PDB symbol dictionary ({names, bases}) from an llvm-pdbutil dump.

Replaces the DIA COM dependency of build_symbol_dictionary.py on machines
without a registered msdia. Input is `llvm-pdbutil dump --types <pdb>` output.
"""
import argparse
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from ds2_assets import sdbm

REC = re.compile(r"^\s*0x([0-9A-Fa-f]+) \| (LF_\w+) \[size = \d+\](?: `(.*?)`)?\s*$")
FIELDLIST_REF = re.compile(r"field list: 0x([0-9A-Fa-f]+)")
MEMBER = re.compile(r"^\s*- LF_MEMBER \[name = `(.*?)`")
BCLASS_TYPE = re.compile(r"^\s*type = 0x([0-9A-Fa-f]+),")
UDT_KINDS = {"LF_CLASS", "LF_STRUCTURE", "LF_UNION", "LF_ENUM"}


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("types_dump", type=Path)
    ap.add_argument("--output", type=Path, required=True)
    args = ap.parse_args()

    names = {}
    bases = {}

    def add(name):
        names.setdefault(f"{sdbm(name):08X}", set()).add(name)

    rec_name = {}          # record id -> name (all records with a backtick name)
    rec_kind = {}          # record id -> kind
    class_fields = {}      # class record id -> field list id
    fl_bclasses = {}       # field list id -> [base record ids]
    fl_members = {}        # field list id -> [member names]

    cur = None             # current record id
    cur_kind = None
    pending_bclass = None

    with args.types_dump.open("r", encoding="utf-8", errors="replace") as fh:
        for line in fh:
            m = REC.match(line)
            if m:
                rid = int(m.group(1), 16)
                cur, cur_kind = rid, m.group(2)
                pending_bclass = None
                if m.group(3):
                    rec_name[rid] = m.group(3)
                    rec_kind[rid] = cur_kind
                if cur_kind == "LF_FIELDLIST":
                    fl_bclasses.setdefault(rid, [])
                    fl_members.setdefault(rid, [])
                continue
            if cur is None:
                continue
            m = FIELDLIST_REF.search(line)
            if m and cur_kind in UDT_KINDS:
                class_fields[cur] = int(m.group(1), 16)
                continue
            if cur_kind == "LF_FIELDLIST":
                if line.lstrip().startswith("- LF_BCLASS"):
                    pending_bclass = cur
                    continue
                if pending_bclass is not None:
                    m = BCLASS_TYPE.match(line)
                    if m:
                        fl_bclasses[cur].append(int(m.group(1), 16))
                        pending_bclass = None
                        continue
                m = MEMBER.match(line)
                if m:
                    fl_members[cur].append(m.group(1))
                    pending_bclass = None
                    continue
                pending_bclass = None

    for rid, kind in rec_kind.items():
        if kind not in UDT_KINDS:
            continue
        name = rec_name[rid]
        if not name.startswith(("EARS::", "EA::")) or "<" in name:
            continue
        add(name.rsplit("::", 1)[-1])
        if name.endswith("::Attributes"):
            add(name.rsplit("::", 2)[-2])
            fid = class_fields.get(rid)
            if fid is not None:
                for field in fl_members.get(fid, []):
                    add(field)
        if name.startswith("EARS::Modules::") and name.count("::") == 2:
            fid = class_fields.get(rid)
            if fid is not None:
                bases[name] = [rec_name[b] for b in fl_bclasses.get(fid, []) if b in rec_name]

    args.output.write_text(json.dumps({"names": {k: sorted(v) for k, v in names.items()},
                                       "bases": bases}, indent=2), encoding="utf-8")
    print(f"Wrote {len(names)} hashes and {len(bases)} class inheritance records")


if __name__ == "__main__":
    main()
