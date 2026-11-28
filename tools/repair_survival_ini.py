#!/usr/bin/env python3
"""Add the survival sections a DS2United.ini is missing ([Wave1]..[Wave10], [Escalation], ...).

Without [WaveN] sections survival has nothing to spawn and every round ends at once
(DS2Randomizer.log: "survival config warning: no [Wave1] Enemies line: nothing to play").

    py -3 tools\\repair_survival_ini.py "C:\\...\\Dead Space 2\\plugins\\DS2United.ini"

Sections already in the file are left alone, also their values; whole missing sections are
copied, with their comments, from DS2Survival.ini next to this repository's root. Keys missing
from an existing [Survival] section are only listed. The file is backed up once as
DS2United.ini.before-survival-repair.bak and replaced atomically. --dry-run shows what would change.
"""
from __future__ import annotations

import argparse
import os
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HEADER = re.compile(r"^\s*\[([^\]]+)\]\s*$")


def split_sections(text: str) -> list[tuple[str | None, list[str]]]:
    """[(section name or None for the preamble, its lines incl. the comments above the next header)]."""
    out: list[tuple[str | None, list[str]]] = [(None, [])]
    for line in text.splitlines():
        m = HEADER.match(line)
        if m:
            # comments directly above a header belong to that section
            lead: list[str] = []
            prev = out[-1][1]
            while prev and prev[-1].lstrip().startswith(";"):
                lead.insert(0, prev.pop())
            out.append((m.group(1).strip(), lead + [line]))
        else:
            out[-1][1].append(line)
    return out


def keys_of(lines: list[str]) -> set[str]:
    return {l.split("=", 1)[0].strip().lower() for l in lines if "=" in l and not l.lstrip().startswith(";")}


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("ini", type=Path, help="the game's plugins\\DS2United.ini")
    ap.add_argument("--template", type=Path, default=ROOT / "DS2Survival.ini")
    ap.add_argument("--dry-run", action="store_true")
    a = ap.parse_args()
    raw = a.ini.read_bytes()
    try:
        text = raw.decode("utf-8-sig")
    except UnicodeDecodeError:
        text = raw.decode("cp1252")
    eol = "\r\n" if "\r\n" in text else "\n"
    have = {name.lower(): lines for name, lines in split_sections(text) if name}
    template = split_sections(a.template.read_text(encoding="utf-8-sig"))
    added, missing_keys = [], []
    extra: list[str] = []
    for name, lines in template:
        if not name:
            continue
        if name.lower() in have:
            lost = sorted(keys_of(lines) - keys_of(have[name.lower()]))
            if lost:
                shown = ", ".join(lost[:6]) + (f" and {len(lost) - 6} more" if len(lost) > 6 else "")
                missing_keys.append(f"[{name}] {shown}")
            continue
        added.append(name)
        while lines and not lines[-1].strip():
            lines = lines[:-1]
        extra += [""] + lines
    print(f"{a.ini}: {len(have)} sections")
    print("adding: " + (", ".join(f"[{n}]" for n in added) if added else "nothing, every survival section is there"))
    for m in missing_keys:
        print("  existing section without template keys (built-in values apply): " + m)
    if "survival" in have:
        enabled = [l for l in have["survival"] if l.split("=", 1)[0].strip().lower() == "enabled"]
        print("  your [Survival] " + (enabled[0].strip() if enabled else "has no Enabled line (survival off)"))
    if not added or a.dry_run:
        return 0
    backup = a.ini.with_name(a.ini.name + ".before-survival-repair.bak")
    if not backup.exists():
        backup.write_bytes(raw)
        print(f"backup: {backup}")
    body = text.rstrip("\r\n").splitlines() + extra
    tmp = a.ini.with_name(a.ini.name + ".tmp")
    tmp.write_bytes((eol.join(body) + eol).encode("utf-8"))
    os.replace(tmp, a.ini)
    print("written. Start the game again; DS2Randomizer.log should no longer say 'nothing to play'.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
