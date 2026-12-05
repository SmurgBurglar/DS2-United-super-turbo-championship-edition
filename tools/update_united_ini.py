#!/usr/bin/env python3
"""Update an installed plugins\\DS2United.ini to a new version without losing its settings.

    py -3 tools\\update_united_ini.py <new> <installed> <defaults> <output>

  new        the new version's complete INI (build\\DS2United.ini from build_united_ini.py)
  installed  the game's plugins\\DS2United.ini as it is now (may be missing: then <new>)
  defaults   the complete INI the last install came with (may be missing: the first update)
  output     where the updated INI goes

The output is <new> line for line (its sections, comments and order), each setting's value
chosen as a three-way merge:
  - a setting the player changed (installed differs from the old defaults): the player's value;
  - a setting the player left at the old default: the new default (a default this version
    changed reaches the player);
  - without the old defaults (the first update): the player's value wherever the file has one;
  - a setting new in this version: its default.
Settings the installed file has and the new version does not (a player's own, or an old key)
are kept at the end of their section, marked; sections only the installed file has, at the end.
Keys and section names compare as Windows does (case-insensitive, the first of a name counts).
A report of what was kept and what changed goes to stdout.

tools/ini_default_history.txt lists the defaults a setting had in earlier versions ("[Section]
Key = old, older"): a value that was once the default counts as left alone too, so it follows
the new default (the first update after a value was set by an older install, or a setting whose
default changed more than once, 25.11.: AirTimer stayed 1 while the default went to 3).
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

HEADER = re.compile(r"^\s*\[([^\]]+)\]\s*$")


def read(path: Path) -> list[str]:
    return path.read_bytes().decode("latin-1").lstrip("﻿").replace("\r\n", "\n").replace("\r", "\n").split("\n")


def key_of(line: str):
    s = line.strip()
    if not s or s[0] in ";#" or HEADER.match(line) or "=" not in s:
        return None
    return s.split("=", 1)[0].strip().lower() or None


def value_of(line: str) -> str:
    return line.split("=", 1)[1].strip()


def same(a: str, b: str) -> bool:
    """Equal as the plugins read them (an inline ; comment is not part of a number)."""
    return a.split(";", 1)[0].strip() == b.split(";", 1)[0].strip()


def parse(lines: list[str]):
    """What Windows reads: {section: {key: (name as written, raw value)}} and the section order."""
    values: dict[str, dict[str, tuple[str, str]]] = {}
    order: list[str] = []
    names: dict[str, str] = {}
    cur = None
    skip = False
    for line in lines:
        m = HEADER.match(line)
        if m:
            cur = m.group(1).strip().lower()
            skip = cur in values
            if not skip:
                values[cur] = {}
                order.append(cur)
                names[cur] = m.group(1).strip()
            continue
        k = key_of(line)
        if k and cur and not skip and k not in values[cur]:
            values[cur][k] = (line.split("=", 1)[0].strip(), value_of(line))
    return values, order, names


def read_history(path: Path) -> dict[str, dict[str, list[str]]]:
    """[section] key = value, value ... -> {section: {key: [values]}} (lower-case names)."""
    history: dict[str, dict[str, list[str]]] = {}
    if not path.is_file():
        return history
    section = None
    for line in read(path):
        m = HEADER.match(line)
        if m:
            section = m.group(1).strip().lower()
            continue
        k = key_of(line)
        if k and section:
            history.setdefault(section, {})[k] = [v.strip() for v in value_of(line).split(",") if v.strip()]
    return history


HISTORY = read_history(Path(__file__).resolve().parent / "ini_default_history.txt")


def merge(new: list[str], installed: list[str] | None, defaults: list[str] | None):
    mine = parse(installed)[0] if installed is not None else {}
    # The display-only UIInputDevice setting has a different meaning.
    mine.get("controls", {}).pop("inputdevice", None)
    old = parse(defaults)[0] if defaults is not None else None
    newv, new_order, _ = parse(new)
    report = {"yours": [], "updated": [], "added": [], "extra": [], "sections": []}
    out: list[str] = []
    cur = None
    written: set[tuple[str, str]] = set()

    def flush_extra(section):
        if section is None or section not in mine:
            return
        extra = [(k, v) for k, v in mine[section].items() if k not in newv.get(section, {})]
        if not extra:
            return
        # before the section's trailing blank lines
        tail = []
        while out and not out[-1].strip():
            tail.append(out.pop())
        out.append("; kept from your DS2United.ini (not a setting of this version):")
        for k, (name, value) in extra:
            out.append(f"{name}={value}")
            report["extra"].append(f"[{section}] {name}")
        out.extend(tail)

    for line in new:
        m = HEADER.match(line)
        if m:
            flush_extra(cur)   # sections are unique in a built INI
            cur = m.group(1).strip().lower()
            out.append(line)
            continue
        k = key_of(line)
        if not k or cur is None or (cur, k) in written:
            out.append(line)
            continue
        written.add((cur, k))
        default = value_of(line)
        name = line.split("=", 1)[0].strip()
        have = mine.get(cur, {}).get(k)
        if have is None:
            if installed is not None:
                report["added"].append(f"[{cur}] {name}={default}")
            out.append(line)
            continue
        value = have[1]
        was = old.get(cur, {}).get(k) if old is not None else None
        past = HISTORY.get(cur, {}).get(k, [])
        if same(value, default):
            out.append(line)
        elif was is not None and same(value, was[1]):
            report["updated"].append(f"[{cur}] {name}: {value} -> {default} (the default changed; you had the old one)")
            out.append(line)
        elif any(same(value, p) for p in past):
            report["updated"].append(f"[{cur}] {name}: {value} -> {default} (an earlier version's default)")
            out.append(line)
        else:
            report["yours"].append(f"[{cur}] {name}={value} (default {default})")
            out.append(f"{name}={value}")
    flush_extra(cur)
    for section, keys in mine.items():
        if section in newv or not keys:
            continue
        name = parse(installed)[2].get(section, section)
        while out and not out[-1].strip():
            out.pop()
        out += ["", "; kept from your DS2United.ini (a section this version does not have):", f"[{name}]"]
        out += [f"{n}={v}" for n, v in keys.values()]
        report["sections"].append(f"[{name}]")
    while out and not out[-1].strip():
        out.pop()
    return out, report


def main(argv: list[str]) -> int:
    if len(argv) != 5:
        print(__doc__)
        return 2
    new_path, installed_path, defaults_path, output = (Path(a) for a in argv[1:])
    new = read(new_path)
    installed = read(installed_path) if installed_path.is_file() else None
    defaults = read(defaults_path) if defaults_path.is_file() else None
    lines, report = merge(new, installed, defaults)
    # the result must read as intended: every new key present once, the player's values where kept
    values, _, _ = parse(lines)
    newv = parse(new)[0]
    missing = [f"[{s}] {k}" for s, keys in newv.items() for k in keys if k not in values.get(s, {})]
    if missing:
        print("NOT written, settings missing after the merge: " + ", ".join(missing[:20]))
        return 1
    Path(output).parent.mkdir(parents=True, exist_ok=True)
    Path(output).write_bytes(("\r\n".join(lines) + "\r\n").encode("latin-1"))
    if installed is None:
        print("  DS2United.ini: none installed yet, the new one as it comes")
        return 0
    print(f"  DS2United.ini updated, your settings kept ({'three-way, against the last install' if defaults is not None else 'first update: every value you have is kept'}):")
    for title, key in (("your settings kept", "yours"), ("defaults updated", "updated"), ("new settings", "added"),
                       ("your extra settings kept", "extra"), ("your extra sections kept", "sections")):
        items = report[key]
        if not items:
            continue
        print(f"    {title}: {len(items)}")
        for item in items[:30]:
            print(f"      {item}")
        if len(items) > 30:
            print(f"      ... and {len(items) - 30} more")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
