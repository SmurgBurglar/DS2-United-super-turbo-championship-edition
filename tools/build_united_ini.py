#!/usr/bin/env python3
"""Build a fresh, complete plugins\\DS2United.ini from the repository's templates.

The game reads one merged DS2United.ini. DS2UnitedConfig.exe builds it from four files, and
this script does the same (tools/RandomizerConfig/Merge.cs, Merger.Build), so the result is the
"recommended" settings file with every feature of this tree:

  1. tools/RandomizerConfig/Recommended.ini  the randomizer       ([DS2Randomizer], [Weights] ...)
  2. DS2United.ini                           co-op, bots, browser ([Coop], [Bot], [Browser] ...)
  3. DS2Survival.ini                         survival and modes   ([Survival], [Wave1] ..., [Buffs])
  4. DS2BotProfiles.ini                      bot personalities

Rules (as Merge.cs): each file's sections follow in that order with their comments. A section an
earlier file already has is merged into it (Windows reads only the first section of a name); a
key both have keeps the first value and the later line is commented out. A key before any
section is commented out. The output is checked: every key reads what a plugin read from the
separate files, and no section name appears twice.

    py -3 tools\\build_united_ini.py [output path]     (default: build\\DS2United.ini)
"""
from __future__ import annotations

import datetime
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCES = [
    ("DS2Randomizer.ini", ROOT / "tools" / "RandomizerConfig" / "Recommended.ini", "the randomizer"),
    ("DS2Coop.ini", ROOT / "DS2United.ini", "co-op, bots, survival maps and versus"),
    ("DS2Survival.ini", ROOT / "DS2Survival.ini", "survival waves and modes"),
    ("DS2BotProfiles.ini", ROOT / "DS2BotProfiles.ini", "companion bot personalities"),
]
HEADER = re.compile(r"^\s*\[([^\]]+)\]\s*$")


def key_of(line: str):
    s = line.strip()
    if not s or s.startswith(";") or s.startswith("#") or HEADER.match(line) or "=" not in s:
        return None
    return s.split("=", 1)[0].strip().lower() or None


def read(path: Path) -> list[str]:
    text = path.read_bytes().decode("utf-8-sig")
    if any(ord(c) > 127 for c in text):
        raise SystemExit(f"{path}: non-ASCII text; the plugins read the INI as ANSI")
    return text.splitlines()


def build() -> tuple[list[str], dict]:
    out: list[str] = []
    stamp = datetime.date.today().isoformat()
    out += [";" + "=" * 70, "; Dead Space 2 United by Hafer", ";" + "=" * 70, ";",
            "; Every setting of Dead Space 2 United plugins in one file. DS2UnitedConfig.exe",
            "; edits it, a text editor works too. Restart the game after editing.",
            "; While this file exists the plugins read only this one, not",
            "; DS2Randomizer.ini, DS2Coop.ini, DS2Survival.ini or DS2BotProfiles.ini.",
            "; Made from " + ", ".join(n for n, _, _ in SOURCES) + " on " + stamp + " (tools/build_united_ini.py)."]
    sections: dict[str, dict] = {}   # lower name -> {"name", "keys": set, "end": index after its last line}
    expected: dict[tuple[str, str], str] = {}
    order: list[str] = []
    for name, path, purpose in SOURCES:
        lines = read(path)
        if out and out[-1].strip():
            out.append("")
        out += [";" + "=" * 70, f"; From {name}: {purpose}", ";" + "=" * 70, ""]
        target = None          # an earlier section this file's section merges into
        current = None         # the section the lines belong to
        insert = None          # where merged lines go
        pending_comments: list[str] = []
        for raw in lines:
            m = HEADER.match(raw)
            if m:
                sec = m.group(1).strip()
                low = sec.lower()
                current = low
                if low in sections:
                    target = low
                    insert = sections[low]["end"]
                    # comments right above the header go along with it
                    for c in pending_comments:
                        out.insert(insert, c); insert += 1
                        for s in sections.values():
                            if s["end"] >= insert and s is not sections[low]: s["end"] += 1
                    sections[low]["end"] = insert
                    pending_comments = []
                    continue
                target = None
                out += pending_comments
                pending_comments = []
                out.append(raw)
                sections[low] = {"name": sec, "keys": set(), "end": len(out)}
                order.append(low)
                continue
            k = key_of(raw)
            line = raw
            if k and current is None:
                line = "; " + raw.lstrip()
                k = None
            if k:
                sec = sections[current]
                if k in sec["keys"]:
                    line = "; " + raw.lstrip()   # a later duplicate: the first value stays
                else:
                    sec["keys"].add(k)
                    expected.setdefault((current, k), raw.split("=", 1)[1].split(";", 1)[0].strip())
            if target is not None:
                # into the earlier section
                if not raw.strip() and k is None and line == raw:
                    pending_comments.append(line)
                    continue
                for c in pending_comments:
                    out.insert(insert, c); insert += 1
                pending_comments = []
                out.insert(insert, line); insert += 1
                sections[target]["end"] = insert
                for low2, s in sections.items():
                    if low2 != target and s["end"] >= insert - 1 and s["end"] > sections[target]["end"] - 1 and order.index(low2) > order.index(target):
                        s["end"] += 1
                continue
            if line.strip().startswith(";") and k is None and current is not None:
                pending_comments.append(line)
                continue
            out += pending_comments
            pending_comments = []
            out.append(line)
            if current is not None:
                sections[current]["end"] = len(out)
        out += pending_comments
    return out, expected


def parse(lines: list[str]):
    """What Windows reads: the first section of a name, the first value of a key in it."""
    seen_sections: list[str] = []
    values: dict[tuple[str, str], str] = {}
    cur = None
    skip = False
    for line in lines:
        m = HEADER.match(line)
        if m:
            cur = m.group(1).strip().lower()
            skip = cur in seen_sections
            seen_sections.append(cur)
            continue
        k = key_of(line)
        if k and cur and not skip and (cur, k) not in values:
            values[(cur, k)] = line.split("=", 1)[1].split(";", 1)[0].strip()
    return seen_sections, values


def main() -> int:
    target = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build" / "DS2United.ini"
    lines, expected = build()
    sections, values = parse(lines)
    problems = [f"[{s}] appears {sections.count(s)} times" for s in sorted(set(sections)) if sections.count(s) > 1]
    for (sec, key), value in expected.items():
        if values.get((sec, key)) != value:
            problems.append(f"[{sec}] {key}: expected {value!r}, reads {values.get((sec, key))!r}")
    extra = [k for k in values if k not in expected]
    problems += [f"[{s}] {k} is new" for s, k in extra]
    if problems:
        print("NOT written, the merge does not read back:")
        for p in problems[:40]:
            print("  " + p)
        return 1
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(("\r\n".join(lines) + "\r\n").encode("ascii"))
    print(f"{target}: {len(set(sections))} sections, {len(values)} keys, every value checked")
    return 0


if __name__ == "__main__":
    sys.exit(main())
