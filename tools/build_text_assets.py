"""Build randomizer/ds2coop_text_assets.str (and .toc): the game's fonts with two additions (0.1.3.419).

    python tools/build_text_assets.py --game "C:/.../Dead Space 2" [--out DIR] [--check]
    python tools/build_text_assets.py --stock-str S.str --stock-toc S.toc --out DIR

The copy is the stock text_assets\\text_assets_global.str (DS2DAT0) with:
  - the controller prompts of the button font (buttons.ffn) drawn as PS4 buttons: the
    Xbox pictures in its texture are painted over with assets/ps4_prompts/<code>.png
    (tools/prepare_ps4_prompts.py); the texture keeps its size, the glyph table stays
  - a sixth font, ds2u_unitology.ffn with its texture: the Unitology alphabet
    (tools/unitology-dead-space.ttf) for ' '..'~' and the 13 curse icons as the
    characters U+E000..U+E00C (survival_curses order, Frail first). Nothing in the game
    asks for it by name yet: the plugin looks for it in memory and logs whether the game
    took it in the way it took its own five ([Menu] TextAssets).
Everything else is copied byte for byte. The .toc is the stock one with the stream's
content size raised by what the copy adds.

What the game reads (14.12., from the five stock fonts):
  FFN 'TNOF' (version 7): +4 size, +10 glyph count, +12 glyph table offset (0x454),
    +0x14 about the widest glyph, +0x18 line height, +0x1C ascent, +0x20 name (32 bytes);
    +0x40 a table of 256 words: [0] the offset of the code page region, [high byte + 1]
    the offset of that code page's array in it (4 + 0x400 k), 0 for code pages without
    glyphs; the arrays (256 words each) are all zero in the file.
    A glyph is 24 bytes: code, width, height, advance, x offset, y offset (from the line
    top), u0 v0 u1 v1 in 1/16 texel, a kerning word (0 in ishimura_sans_bold).
  Its texture is a tg4h/tg4d pair of the font's name in the set assets_shared_fonts,
  DXT5 with 3 levels; texture id = CRC-32(set name + name), as for every texture.
  The FFN asset header carries an id three times and one more word (a pipeline number
  that no name hash reproduces): the new font gets ids of its own.
"""
import argparse
import struct
import sys
import zlib
from pathlib import Path

from PIL import Image, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
import frontend_str as fs  # noqa: E402
from apx_edit import dxt5_encode, dxt_decode  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
STOCK_STR = "text_assets\\text_assets_global.str"
STOCK_TOC = "text_assets\\text_assets_global.toc"
OUT_STEM = "ds2coop_text_assets"
FONT_NAME = b"ds2u_unitology"
TTF = ROOT / "tools" / "unitology-dead-space.ttf"
PROMPTS = ROOT / "assets" / "ps4_prompts"
ICONS = ROOT / "assets" / "curse_icons"
CURSES = ["frail", "thick_skin", "drought", "poverty", "stasis_jam", "horde", "phantom", "twitchy", "play_time", "pop", "hunted", "miasma", "regeneration"]
ICON_BASE = 0xE000
SET_NAME = b"assets_shared_fonts"
# metrics of ishimura_sans_bold, the game's main text font, so the new one sits the same
LINE_HEIGHT, ASCENT, BASELINE, CAP_HEIGHT = 46, 42, 39, 25
ATLAS_W, ATLAS_H, LEVELS, PAD = 512, 256, 3, 4
GLYPH_OFFSET = 0x454
FFN_KIND_WORD = 0x32A046EE


def ffn_bytes(name, glyphs, widest):
    """glyphs: [(code, w, h, advance, xoff, yoff, u0, v0, u1, v1)] in 1/16 texel for the uv."""
    glyphs = sorted(glyphs)
    pages = sorted({g[0] >> 8 for g in glyphs})
    region = GLYPH_OFFSET + 24 * len(glyphs)
    size = region + 4 + 0x400 * len(pages)
    out = bytearray(size)
    out[0:4] = b"TNOF"
    struct.pack_into("<IHHII", out, 4, size, 7, len(glyphs), GLYPH_OFFSET, 0)
    struct.pack_into("<III", out, 0x14, widest, LINE_HEIGHT, ASCENT)
    assert len(name) < 32
    out[0x20:0x20 + len(name)] = name
    struct.pack_into("<I", out, 0x40, region)
    for k, page in enumerate(pages):
        struct.pack_into("<I", out, 0x40 + 4 * (page + 1), 4 + 0x400 * k)
    for i, g in enumerate(glyphs):
        struct.pack_into("<HHHHhhHHHHI", out, GLYPH_OFFSET + 24 * i, *g, 0)
    return bytes(out)


def read_ffn(data):
    """(header words, glyphs) of an FFN, for the round trip check and the stock fonts."""
    if data[:4] != b"TNOF":
        raise ValueError("not an FFN")
    size, version, count, offset = struct.unpack_from("<IHHI", data, 4)
    if size != len(data) or version != 7 or offset != GLYPH_OFFSET:
        raise ValueError("FFN header: size %d/%d version %d offset %#x" % (size, len(data), version, offset))
    glyphs = [struct.unpack_from("<HHHHhhHHHHI", data, offset + 24 * i) for i in range(count)]
    table = struct.unpack_from("<256I", data, 0x40)
    if table[0] != offset + 24 * count:
        raise ValueError("FFN code page region not after the glyphs")
    used = sorted(i - 1 for i in range(1, 256) if table[i])
    if set(used) != {g[0] >> 8 for g in glyphs}:
        raise ValueError("FFN code page table does not match its glyphs")
    return struct.unpack_from("<3I", data, 0x14), glyphs


def levels(img):
    """The texture's 3 DXT5 levels."""
    out = bytearray()
    w, h = img.size
    for i in range(LEVELS):
        out += dxt5_encode(img if i == 0 else img.resize((w >> i, h >> i), Image.Resampling.LANCZOS))
    return bytes(out)


def unpack_levels(data, w, h):
    sizes = [(w >> i) * (h >> i) for i in range(LEVELS)]
    if sum(sizes) != len(data):
        raise ValueError("texture data %d bytes, %d levels of %dx%d DXT5 are %d" % (len(data), LEVELS, w, h, sum(sizes)))
    return dxt_decode(data[:sizes[0]], w, h)


def font_glyphs():
    """[(code, RGBA image, xoff, yoff, advance)] for the new font."""
    probe = ImageFont.truetype(str(TTF), 100)
    l, t, r, b = probe.getbbox("H", anchor="ls")
    size = max(8, round(100 * CAP_HEIGHT / (b - t)))
    face = ImageFont.truetype(str(TTF), size)
    out = []
    for code in range(0x20, 0x7F):
        ch = chr(code)
        advance = max(1, round(face.getlength(ch)))
        if ch == " ":
            out.append((code, Image.new("RGBA", (1, 1)), 0, BASELINE - 1, advance))
            continue
        l, t, r, b = face.getbbox(ch, anchor="ls")
        if r <= l or b <= t:
            out.append((code, Image.new("RGBA", (1, 1)), 0, BASELINE - 1, advance))
            continue
        mask = Image.new("L", (r - l, b - t))
        from PIL import ImageDraw
        ImageDraw.Draw(mask).text((-l, -t), ch, font=face, fill=255, anchor="ls")
        glyph = Image.new("RGBA", mask.size, (255, 255, 255, 0))
        glyph.putalpha(mask)
        out.append((code, glyph, l, BASELINE + t, advance))
    icon_side = LINE_HEIGHT - 8
    for i, curse in enumerate(CURSES):
        with Image.open(ICONS / (curse + ".png")) as im:
            icon = im.convert("RGBA").resize((icon_side, icon_side), Image.Resampling.LANCZOS)
        out.append((ICON_BASE + i, icon, 1, (LINE_HEIGHT - icon_side) // 2, icon_side + 2))
    return out


def pack_atlas(items):
    """Shelf packing into ATLAS_W x ATLAS_H; returns the atlas and [(code, w, h, adv, xoff, yoff, uv...)]."""
    atlas = Image.new("RGBA", (ATLAS_W, ATLAS_H), (255, 255, 255, 0))
    x = y = PAD
    shelf = 0
    glyphs = []
    for code, img, xoff, yoff, advance in sorted(items, key=lambda it: -it[1].size[1]):
        w, h = img.size
        if x + w + PAD > ATLAS_W:
            x, y, shelf = PAD, y + shelf + PAD, 0
        if y + h + PAD > ATLAS_H:
            raise SystemExit("the glyphs do not fit %dx%d" % (ATLAS_W, ATLAS_H))
        atlas.alpha_composite(img, (x, y))
        glyphs.append((code, w, h, advance, xoff, yoff, x * 16, y * 16, (x + w) * 16, (y + h) * 16))
        x += w + PAD
        shelf = max(shelf, h)
    return atlas, glyphs


def tg4h_named(stock_header, old, new, tex_word, old_tex_word):
    at = struct.unpack_from("<I", stock_header, 24)[0]
    if stock_header[at:at + len(old) + 1] != old + b"\0":
        raise SystemExit("the texture header's name is not at its offset")
    body = stock_header[:at] + new + b"\0" + stock_header[at + len(old) + 1:]
    if struct.unpack_from("<I", body, 20)[0] != old_tex_word:
        raise SystemExit("the texture header's id is not at +20")
    return body[:20] + struct.pack("<I", tex_word) + body[24:]


def shdr_named(shdr, old, new):
    """An asset header with its name and path renamed, padded to 4 (build_curse_icon_package)."""
    head, rest = shdr[:36], shdr[36:]
    name, path, typ = rest.split(b"\0")[:3]
    out = head + name.replace(old, new) + b"\0" + path.replace(old, new) + b"\0" + typ + b"\0"
    return out + bytes((-len(out)) % 4)


def build(stock, toc):
    assets = fs.group(fs.records(stock))
    by = {}
    for i, (shdr, bodies) in enumerate(assets):
        by[fs.names(shdr)] = i
    need = [("buttons", "tg4h"), ("buttons", "tg4d"), ("buttons.ffn", "FFN")]
    for key in need:
        if key not in by:
            raise SystemExit("the stock text assets hold no %s %s" % key)
    if (FONT_NAME.decode(), "tg4h") in by or (FONT_NAME.decode() + ".ffn", "FFN") in by:
        raise SystemExit("the source already holds %s: give the stock file" % FONT_NAME.decode())
    payload = lambda key: fs.payload(assets[by[key]][1], fs.declared(assets[by[key]][0]))
    report = []
    # 1. the button font's texture, PS4 prompts over the Xbox ones
    bh, bd = payload(("buttons", "tg4h")), payload(("buttons", "tg4d"))
    bw, bhh = struct.unpack_from("<HH", bh, 0x20)
    if (bw, bhh) != (ATLAS_W, ATLAS_H):
        raise SystemExit("the button texture is %dx%d, not %dx%d" % (bw, bhh, ATLAS_W, ATLAS_H))
    sheet = unpack_levels(bd, bw, bhh)
    _, button_glyphs = read_ffn(payload(("buttons.ffn", "FFN")))
    cells = {g[0]: g for g in button_glyphs}
    painted = 0
    for png in sorted(PROMPTS.glob("*.png")):
        code = int(png.stem, 16)
        g = cells.get(code)
        if not g:
            raise SystemExit("buttons.ffn has no glyph %#x for %s" % (code, png.name))
        box = (g[6] // 16, g[7] // 16, g[8] // 16, g[9] // 16)
        with Image.open(png) as im:
            cell = im.convert("RGBA").resize((box[2] - box[0], box[3] - box[1]), Image.Resampling.LANCZOS)
        sheet.paste(Image.new("RGBA", cell.size, (255, 255, 255, 0)), box[:2])
        sheet.alpha_composite(cell, box[:2])
        painted += 1
    new_bd = levels(sheet)
    assert len(new_bd) == len(bd)
    i = by[("buttons", "tg4d")]
    assets[i] = (assets[i][0], fs.rpak(new_bd))
    report.append("buttons: %d PS4 prompts painted over the Xbox ones" % painted)
    # 2. the new font: texture (from the button texture's headers, same size) and glyph table
    atlas, glyphs = pack_atlas(font_glyphs())
    widest = max(g[1] for g in glyphs) + 1
    ffn = ffn_bytes(FONT_NAME, glyphs, widest)
    header, back = read_ffn(ffn)
    assert header == (widest, LINE_HEIGHT, ASCENT) and len(back) == len(glyphs)
    tex_word = zlib.crc32(SET_NAME + FONT_NAME) & 0xFFFFFFFF
    old_tex_word = zlib.crc32(SET_NAME + b"buttons") & 0xFFFFFFFF
    if struct.unpack_from("<I", bh, 20)[0] != old_tex_word:
        raise SystemExit("the texture id rule does not hold for buttons")
    th = tg4h_named(bh, b"buttons", FONT_NAME, tex_word, old_tex_word)
    hs = shdr_named(assets[by[("buttons", "tg4h")]][0], b"buttons", FONT_NAME)
    hs = hs[:28] + struct.pack("<II", tex_word, len(th)) + hs[36:]
    td = levels(atlas)
    ds = shdr_named(assets[by[("buttons", "tg4d")]][0], b"buttons", FONT_NAME)
    ds = ds[:28] + struct.pack("<II", tex_word, len(td)) + ds[36:]
    fshdr = shdr_named(assets[by[("buttons.ffn", "FFN")]][0], b"buttons", FONT_NAME)
    if struct.unpack_from("<I", fshdr, 12)[0] != FFN_KIND_WORD:
        raise SystemExit("the font header's kind word is not %08X" % FFN_KIND_WORD)
    rid = zlib.crc32(FONT_NAME + b".ffn") & 0xFFFFFFFF
    last = zlib.crc32(b"ds2united font " + FONT_NAME) & 0xFFFFFFFF
    fshdr = fshdr[:16] + struct.pack("<4II", rid, rid, rid, last, len(ffn)) + fshdr[36:]
    ids = {struct.unpack_from("<I", s, 16)[0] for s, _ in assets}
    if rid in ids:
        raise SystemExit("the new font's id %08X is taken" % rid)
    # textures after the last stock texture, the font after the last stock font
    last_tex = max(i for i, (s, _) in enumerate(assets) if fs.names(s)[1] == "tg4d")
    last_ffn = max(i for i, (s, _) in enumerate(assets) if fs.names(s)[1] == "FFN")
    out_assets = assets[:last_tex + 1] + [(hs, fs.rpak(th)), (ds, fs.rpak(td))] + assets[last_tex + 1:last_ffn + 1] + \
        [(fshdr, fs.rpak(ffn))] + assets[last_ffn + 1:]
    added = len(th) + len(td) + len(ffn)
    report.append("%s: %d glyphs (%d letters, %d curse icons at U+%04X), %d+%d+%d bytes, id %08X"
                  % (FONT_NAME.decode(), len(glyphs), len(glyphs) - len(CURSES), len(CURSES), ICON_BASE, len(ffn), len(th), len(td), rid))
    data = fs.frame(out_assets)
    fs.validate(data)
    back = fs.group(fs.records(data))
    if len(back) != len(assets) + 3:
        raise SystemExit("the copy holds %d assets, not %d" % (len(back), len(assets) + 3))
    stock_total = sum(fs.declared(s) for s, _ in assets)
    content = struct.unpack_from("<I", toc, 20)[0]
    if toc[:4] != bytes.fromhex("287bba9c") or content != stock_total:
        raise SystemExit("the stock TOC's content size %d is not the stream's %d" % (content, stock_total))
    new_toc = bytearray(toc)
    struct.pack_into("<I", new_toc, 20, content + added)
    report.append("toc content %d -> %d" % (content, content + added))
    return data, bytes(new_toc), report, atlas


def archived(game, path):
    for archive in sorted(game.glob("DS2DAT*.DAT")):
        try:
            return fs.big_entry(archive, path)
        except SystemExit as error:
            if " holds no " not in str(error):
                raise
    raise SystemExit("%s was not found in the game's archives" % path)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", type=Path)
    ap.add_argument("--stock-str", type=Path)
    ap.add_argument("--stock-toc", type=Path)
    ap.add_argument("--out", type=Path, help="folder for the .str/.toc (default: the game's randomizer folder)")
    ap.add_argument("--atlas", type=Path, help="also write the new font's texture as PNG")
    ap.add_argument("--check", action="store_true", help="build, write nothing")
    a = ap.parse_args()
    if a.stock_str and a.stock_toc:
        stock, toc = a.stock_str.read_bytes(), a.stock_toc.read_bytes()
    elif a.game:
        stock, toc = archived(a.game, STOCK_STR), archived(a.game, STOCK_TOC)
    else:
        raise SystemExit("give --game or --stock-str and --stock-toc")
    data, new_toc, report, atlas = build(stock, toc)
    for line in report:
        print("text assets: " + line)
    print("text assets: %d -> %d bytes" % (len(stock), len(data)))
    if a.atlas:
        atlas.save(a.atlas)
    if a.check:
        return
    folder = a.out or (a.game / "randomizer" if a.game else None)
    if not folder:
        raise SystemExit("give --out")
    folder.mkdir(parents=True, exist_ok=True)
    for suffix, body in ((".str", data), (".toc", new_toc)):
        path = folder / (OUT_STEM + suffix)
        temp = path.with_suffix(suffix + ".tmp")
        temp.write_bytes(body)
        temp.replace(path)
        print("text assets: wrote %s" % path)


if __name__ == "__main__":
    main()
