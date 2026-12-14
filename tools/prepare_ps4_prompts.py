"""Cut the PS4 controller prompts for the game's button font out of Arks' asset pack.

    python tools/prepare_ps4_prompts.py "assets/PS4 BUTTONS - Premium Assets"

Writes assets/ps4_prompts/<code>.png (64x64 RGBA), one per Xbox prompt of the game's
buttons.ffn they take the place of (tools/build_text_assets.py), and CREDITS.txt. Only
these 13 small pictures are kept in the repository, not the pack.

UI Elements: "PS4 Buttons" by Mikkel Julian 'Arks' Petersen (Arks @ScissorMarks),
https://arks.itch.io/ps4-buttons. PlayStation is a registered trademark of Sony
Interactive Entertainment.
"""
import argparse
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "assets" / "ps4_prompts"
SIDE = 64
# the game's buttons.ffn code (its Xbox picture) -> the PS4 picture in the pack
PROMPTS = {
    0x00: "Other Inputs/Button - PS Options.png",                # Start
    0x01: "Other Inputs/Button - PS Share.png",                  # Back
    0x02: "R and L Inputs/Button - PS L2.png",                   # LT
    0x03: "R and L Inputs/Button - PS L1 – 2.png",          # LB
    0x04: "R and L Inputs/Button - PS R2.png",                   # RT
    0x05: "R and L Inputs/Button - PS R1 – 2.png",          # RB
    0x06: "Directional Arrows/Button - PS Directional Arrows.png",   # D-pad (0x06-0x09 share one cell)
    0x0A: "Main Buttons/Button - PS Square 2.png",               # X
    0x0B: "Main Buttons/Button - PS Circle 2.png",               # B
    0x0C: "Main Buttons/Button - PS Triangle 2.png",             # Y
    0x0D: "Main Buttons/Button - PS Cross 2.png",                # A
    0x0E: "R and L Inputs/Button - PS L3.png",                   # LS
    0x0F: "R and L Inputs/Button - PS R3.png",                   # RS
}
CREDITS = """PS4 controller prompts for the game's button font (tools/build_text_assets.py).

UI Elements: "PS4 Buttons" by Mikkel Julian 'Arks' Petersen (Arks @ScissorMarks)
  https://arks.itch.io/ps4-buttons
  https://arks.itch.io
  @ScissorMarks on Twitter

Cut to 64x64 by tools/prepare_ps4_prompts.py; the file name is the buttons.ffn code.
PlayStation is a registered trademark of Sony Interactive Entertainment.
"""


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("pack", type=Path)
    a = ap.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    for code, name in PROMPTS.items():
        with Image.open(a.pack / name) as im:
            cell = im.convert("RGBA").resize((SIDE, SIDE), Image.Resampling.LANCZOS)
        cell.save(OUT / ("%02x.png" % code), optimize=True)
    (OUT / "CREDITS.txt").write_text(CREDITS, encoding="utf-8", newline="\n")
    print("%s: %d prompts" % (OUT, len(PROMPTS)))


if __name__ == "__main__":
    main()
