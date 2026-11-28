"""Copies the new DS2United.ini with the player's name ([Nameplate] Name) from the old one kept.

    python tools/keep_ini_name.py OLD.ini NEW.ini OUT.ini

A fresh install (install_ds2united.cmd freshini, the updater's default) replaces the settings
with the new defaults; the name the player typed at the name prompt stays. Without an old file,
or no name in it, OUT is NEW as it is.
"""
import re
import sys


def read_name(path):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            lines = f.read().splitlines()
    except OSError:
        return ""
    section = ""
    for line in lines:
        s = line.strip()
        if s.startswith("[") and s.endswith("]"):
            section = s[1:-1].strip().lower()
        elif section == "nameplate" and re.match(r"(?i)name\s*=", s):
            return s.split("=", 1)[1].strip()
    return ""


def main():
    old, new, out = sys.argv[1:4]
    name = read_name(old)
    with open(new, encoding="utf-8", errors="replace", newline="") as f:
        text = f.read()
    if name:
        nl = "\r\n" if "\r\n" in text else "\n"
        lines = text.split(nl)
        section = ""
        for i, line in enumerate(lines):
            s = line.strip()
            if s.startswith("[") and s.endswith("]"):
                section = s[1:-1].strip().lower()
            elif section == "nameplate" and re.match(r"(?i)name\s*=", s):
                lines[i] = "Name=" + name
                print("  kept      [Nameplate] Name=" + name)
                break
        text = nl.join(lines)
    with open(out, "w", encoding="utf-8", newline="") as f:
        f.write(text)


if __name__ == "__main__":
    main()
