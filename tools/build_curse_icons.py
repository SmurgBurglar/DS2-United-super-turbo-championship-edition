"""Placeholder icons for the curses (0.194): a white symbol in a white ring on a dark disc, 128x128
RGBA PNG each (assets/curse_icons/<curse>.png) and a preview sheet. Drawn at 4x and scaled down.
The symbols are simple shapes of our own; replace any file with real art of the same size.

    build_curse_icons.py [--out DIR]
"""
import argparse
import math
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter, ImageFont

S = 512            # drawing size (4x)
OUT = 128
C = S // 2
W = (236, 240, 242, 255)
BG = (22, 30, 38, 235)

def base():
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.ellipse([8, 8, S - 8, S - 8], fill=BG)
    d.ellipse([20, 20, S - 20, S - 20], outline=W, width=22)
    return im, d

def heart(d, cx, cy, r, fill=W):
    pts = []
    for i in range(200):
        t = math.pi * 2 * i / 200
        x = 16 * math.sin(t) ** 3
        y = -(13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t))
        pts.append((cx + x * r / 16, cy + y * r / 16))
    d.polygon(pts, fill=fill)

def frail(d):
    heart(d, C, C + 10, 150)
    d.line([(C + 10, C - 120), (C - 30, C - 30), (C + 30, C + 20), (C - 10, C + 120)], fill=BG, width=26, joint="curve")

def thick_skin(d):
    d.polygon([(C, C - 150), (C + 130, C - 100), (C + 115, C + 40), (C, C + 160), (C - 115, C + 40), (C - 130, C - 100)], fill=W)
    d.polygon([(C, C - 105), (C + 85, C - 70), (C + 75, C + 25), (C, C + 110)], fill=BG)

def drought(d):
    # a drop, crossed out
    d.polygon([(C, C - 155), (C + 92, C + 10), (C - 92, C + 10)], fill=W)
    d.ellipse([C - 96, C - 50, C + 96, C + 142], fill=W)
    d.ellipse([C - 46, C + 10, C - 6, C + 80], fill=BG)
    d.line([(C - 150, C + 150), (C + 150, C - 150)], fill=BG, width=48)
    d.line([(C - 150, C + 150), (C + 150, C - 150)], fill=W, width=20)

def poverty(d):
    d.ellipse([C - 140, C - 140, C + 140, C + 140], outline=W, width=24)
    try:
        f = ImageFont.truetype("DejaVuSans-Bold.ttf", 230)
    except OSError:
        f = ImageFont.load_default()
    d.text((C, C + 5), "$", font=f, fill=W, anchor="mm")
    d.line([(C - 120, C + 120), (C + 120, C - 120)], fill=BG, width=50)
    d.line([(C - 120, C + 120), (C + 120, C - 120)], fill=W, width=22)

def stasis_jam(d):
    d.polygon([(C - 110, C - 150), (C + 110, C - 150), (C, C), (C + 110, C + 150), (C - 110, C + 150), (C, C)], fill=W)
    d.polygon([(C - 70, C - 125), (C + 70, C - 125), (C, C - 30)], fill=BG)
    d.line([(C + 40, C + 40), (C - 10, C + 80), (C + 30, C + 125)], fill=BG, width=18)

def horde(d):
    # three figures, the middle one in front
    for x, y, r in [(C - 92, C - 20, 46), (C + 92, C - 20, 46), (C, C + 5, 58)]:
        d.pieslice([x - r * 1.7, y + r * 0.9, x + r * 1.7, y + r * 4.2], 180, 360, fill=W, outline=BG, width=12)
        d.ellipse([x - r, y - r * 1.1, x + r, y + r * 0.9], fill=W, outline=BG, width=12)

def phantom(d):
    d.pieslice([C - 120, C - 150, C + 120, C + 90], 180, 360, fill=W)
    d.rectangle([C - 120, C - 30, C + 120, C + 110], fill=W)
    for i in range(4):
        x = C - 120 + i * 60
        d.polygon([(x, C + 110), (x + 60, C + 110), (x + 30, C + 160)], fill=W)
    d.ellipse([C - 70, C - 60, C - 25, C - 5], fill=BG)
    d.ellipse([C + 25, C - 60, C + 70, C - 5], fill=BG)

def twitchy(d):
    d.polygon([(C + 30, C - 165), (C - 90, C + 20), (C - 5, C + 20), (C - 40, C + 165), (C + 95, C - 30), (C + 10, C - 30), (C + 60, C - 165)], fill=W)

def play_time(d):
    for k in range(3):
        x = C - 90 + k * 90
        d.line([(x + 40, C - 140), (x - 40, C + 140)], fill=W, width=34)

def pop(d):
    pts = []
    for i in range(24):
        r = 165 if i % 2 == 0 else 85
        a = math.pi * 2 * i / 24 - math.pi / 2
        pts.append((C + r * math.cos(a), C + r * math.sin(a)))
    d.polygon(pts, fill=W)
    d.ellipse([C - 50, C - 50, C + 50, C + 50], fill=BG)

def hunted(d):
    d.chord([C - 170, C - 110, C + 170, C + 110], 0, 360, fill=W)
    d.ellipse([C - 80, C - 80, C + 80, C + 80], fill=BG)
    d.ellipse([C - 40, C - 40, C + 40, C + 40], fill=W)
    d.line([(C - 22, C - 80), (C + 22, C + 80)], fill=BG, width=14)

def miasma(d):
    for x, y, r in [(C - 80, C, 70), (C + 80, C, 70), (C, C - 50, 85), (C, C + 30, 75)]:
        d.ellipse([x - r, y - r, x + r, y + r], fill=W)
    for x in (C - 80, C, C + 80):
        d.ellipse([x - 16, C + 120, x + 16, C + 152], fill=W)

def regeneration(d):
    d.arc([C - 140, C - 140, C + 140, C + 140], 200, 340, fill=W, width=34)
    d.arc([C - 140, C - 140, C + 140, C + 140], 20, 160, fill=W, width=34)
    for a, sgn in ((340, 1), (160, 1)):
        t = math.radians(a)
        x, y = C + 140 * math.cos(t), C + 140 * math.sin(t)
        tx, ty = -math.sin(t), math.cos(t)
        d.polygon([(x + tx * 60, y + ty * 60), (x - 50 * math.cos(t) - tx * 10, y - 50 * math.sin(t) - ty * 10),
                   (x + 50 * math.cos(t) - tx * 10, y + 50 * math.sin(t) - ty * 10)], fill=W)
    d.line([(C, C - 60), (C, C + 60)], fill=W, width=30)
    d.line([(C - 60, C), (C + 60, C)], fill=W, width=30)

CURSES = [("frail", "FRAIL", frail), ("thick_skin", "THICK SKIN", thick_skin), ("drought", "DROUGHT", drought),
          ("poverty", "POVERTY", poverty), ("stasis_jam", "STASIS JAM", stasis_jam), ("horde", "HORDE", horde),
          ("phantom", "PHANTOM", phantom), ("twitchy", "TWITCHY", twitchy), ("play_time", "PLAY TIME!", play_time),
          ("pop", "POP!", pop), ("hunted", "HUNTED", hunted), ("miasma", "MIASMA", miasma), ("regeneration", "REGENERATION", regeneration)]

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", type=Path, default=Path(__file__).resolve().parents[1] / "assets" / "curse_icons")
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    icons = []
    for key, name, draw in CURSES:
        im, d = base()
        draw(d)
        # the symbol kept inside the ring: everything outside the inner disc is the ring again
        inner = Image.new("L", (S, S), 0)
        ImageDraw.Draw(inner).ellipse([42, 42, S - 42, S - 42], fill=255)
        ring, rd = base()
        ring.paste(im, (0, 0), inner)
        im = ring
        small = im.resize((OUT, OUT), Image.LANCZOS)
        small.save(a.out / f"{key}.png")
        icons.append((name, small))
    cols, cell = 5, 170
    rows = (len(icons) + cols - 1) // cols
    sheet = Image.new("RGBA", (cols * cell + 20, rows * (cell + 26) + 20), (14, 20, 28, 255))
    sd = ImageDraw.Draw(sheet)
    try:
        f = ImageFont.truetype("DejaVuSans-Bold.ttf", 14)
    except OSError:
        f = ImageFont.load_default()
    for i, (name, im) in enumerate(icons):
        x = 10 + (i % cols) * cell + (cell - OUT) // 2
        y = 10 + (i // cols) * (cell + 26) + 10
        sheet.alpha_composite(im, (x, y))
        sd.text((x + OUT // 2, y + OUT + 18), name, font=f, fill=(220, 225, 230, 255), anchor="mm")
    sheet.convert("RGB").save(a.out / "preview.png")
    print("icons:", len(icons), "->", a.out)

if __name__ == "__main__":
    main()
