"""Build randomizer/ds2coop_curse_icons.str: the curse icons as the game's own effects (0.195).

Like the menu Marker (tools/build_marker_package.py), out of the frontend stream: a flat sprite
effect (ui_fe_arrow.vfx, 736 bytes: one quad drawing the texture it names) copied once per curse,
each pointing at its own texture, a copy of the PC message alert icon's (ui_pc_msgalerticon01,
64x64 DXT5 with 7 levels) with the curse's picture (assets/curse_icons/<curse>.png) in it.
What the game reads, found in the frontend (27.11.):
  - an effect's ID is in its asset header at +16: four words, the resource id three times and one
    more (the title screen's 43 ExecuteVFX GUIDs are exactly these); the mod spawns an effect by it
  - an effect names its texture as text (after "####", a fixed field), the texture's own header
    carries the set name and the texture name; the texture's id is CRC-32 of the set name, then
    CRC-32 of the set name and the texture name joined (0.197: checked on ui_pc_arrow and
    ui_pc_msgalerticon01; 0.195 wrote CRC-32 of the name alone, and the effects drew nothing)
The effects keep their name length (ui_fe_arrow -> ds2u_crs_NN); the textures are ds2u_curse_NN
(at most 15 characters: the effect's texture field holds 16 bytes), their headers resized. Only these 39 assets are in the file.

    build_curse_icon_package.py FRONTEND.str OUT.str [--icons DIR] [--ids OUT.h]
"""
import argparse
import struct
import sys
import zlib
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_marker_package as pkg  # noqa: E402  (records, group, kind, payload, frame, validate)
from apx_edit import dxt5_encode    # noqa: E402

CURSES = ["frail", "thick_skin", "drought", "poverty", "stasis_jam", "horde", "phantom", "twitchy", "play_time", "pop", "hunted", "miasma", "regeneration"]
# 0.202: the PC message alert's icon effect: about 0.175 across (the arrow drew 2 to 5 cm, a speck in
# front of Isaac) and made to show a 64x64 icon
DONOR_VFX = "ui_pc_messagealerticon01.vfx"
DONOR_VFX_STEM = b"ui_pc_messagealerticon01"
DONOR_TEX = b"ui_pc_msgalerticon01"
SIDE = 64


def vfx_stem(i):
    return ("ds2u_crs_%02d" % (i + 1)).encode()          # 11 like ui_fe_arrow


def tex_name(i):
    # 0.200: at most 15 characters: an effect keeps its texture's name in a 16-byte field (a longer
    # one is stored as its tail and a hash, as ui_pc_messagealerticon01.vfx shows); 0.195-0.199
    # wrote 20 characters over it and the effects drew nothing
    return ("ds2u_curse_%02d" % (i + 1)).encode()


def shdr_renamed(shdr, old, new):
    """An asset header with its name and path renamed (their length may change), padded to 4."""
    head, rest = shdr[:36], shdr[36:]
    parts = rest.split(b"\0")
    name, path, typ = parts[0], parts[1], parts[2]
    out = head + name.replace(old, new) + b"\0" + path.replace(old, new) + b"\0" + typ + b"\0"
    return out + bytes((-len(out)) % 4)


def tg4h_renamed(data, old, new):
    """A texture header with its texture name (the last string, at the offset in word 6) renamed."""
    at = struct.unpack_from("<I", data, 24)[0]
    if data[at:at + len(old)] != old or data[at + len(old):at + len(old) + 1] != b"\0":
        raise SystemExit("the texture header's name is not at its offset")
    return data[:at] + new + b"\0" + data[at + len(old) + 1:]


def raw_pieces(data):
    return [b'TADS' + data[i:i + pkg.RAW_PIECE] for i in range(0, len(data), pkg.RAW_PIECE)]


def dxt_levels(img):
    """The 7 levels 64..1 as DXT5 (levels under 4x4 are 4x4 blocks of the scaled picture)."""
    out = bytearray()
    side = SIDE
    while side >= 1:
        level = img.resize((side, side), Image.LANCZOS)
        if side < 4:
            level = level.resize((4, 4), Image.NEAREST)
        out += dxt5_encode(level)
        side //= 2
    return bytes(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("frontend", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("--icons", type=Path, default=Path(__file__).resolve().parents[1] / "assets" / "curse_icons")
    ap.add_argument("--ids", type=Path, help="write the effect GUIDs as a C++ header")
    a = ap.parse_args()
    assets = pkg.group(pkg.records(a.frontend.read_bytes()))
    vfx = th = td = None
    for shdr, bodies in assets:
        name, typ = pkg.kind(shdr)
        if name == DONOR_VFX and typ == "VFX": vfx = (shdr, pkg.payload(bodies, pkg.declared(shdr)))
        if name == DONOR_TEX.decode() and typ == "tg4h": th = (shdr, pkg.payload(bodies, pkg.declared(shdr)))
        if name == DONOR_TEX.decode() and typ == "tg4d": td = (shdr, pkg.payload(bodies, pkg.declared(shdr)))
    if not (vfx and th and td):
        raise SystemExit("donors missing: %s %s %s" % (bool(vfx), bool(th), bool(td)))
    vshdr, vdata = vfx
    if vdata.find(b"####") != 0x7C:
        raise SystemExit("%s: its texture field is not at +0x80" % DONOR_VFX)
    w, h = struct.unpack_from('<HH', th[1], 0x20)
    if (w, h) != (SIDE, SIDE) or len(td[1]) != 5488:
        raise SystemExit("the alert icon texture is not 64x64 DXT5 with 7 levels (%dx%d, %d bytes)" % (w, h, len(td[1])))
    set_word = struct.unpack_from('<I', th[0], 24)[0]
    old_tex_word = struct.unpack_from('<I', th[0], 28)[0]
    out_assets, ids = [], []
    for i, curse in enumerate(CURSES):
        img = Image.open(a.icons / (curse + ".png")).convert("RGBA")
        pixels = dxt_levels(img)
        if len(pixels) != len(td[1]):
            raise SystemExit("level data %d bytes, the donor's %d" % (len(pixels), len(td[1])))
        tname = tex_name(i)
        set_name = th[1].split(b"DXT5\0", 1)[1].split(b"\0")[1] if b"DXT5\0" in th[1] else b""
        if not set_name.startswith(b"shared_"):
            raise SystemExit("the texture set name is not where expected: %r" % set_name)
        tex_word = zlib.crc32(set_name + tname) & 0xFFFFFFFF
        if i == 0:   # the donor's own word must come out of the same rule
            assert zlib.crc32(set_name + DONOR_TEX) & 0xFFFFFFFF == old_tex_word, "the texture id rule does not hold for the donor"
        # the texture header and its data, renamed (same length), a new id word
        hp = tg4h_renamed(th[1], DONOR_TEX, tname).replace(struct.pack('<I', old_tex_word), struct.pack('<I', tex_word))
        hs = shdr_renamed(th[0], DONOR_TEX, tname)
        hs = hs[:28] + struct.pack('<I', tex_word) + struct.pack('<I', len(hp)) + hs[36:]
        ds = shdr_renamed(td[0], DONOR_TEX, tname)
        ds = ds[:28] + struct.pack('<I', tex_word) + ds[32:]
        out_assets.append((hs, raw_pieces(hp)))
        out_assets.append((ds, raw_pieces(pixels)))
        # the effect: renamed, its texture field naming ours, an id of its own
        stem = vfx_stem(i)
        vs = shdr_renamed(vshdr, DONOR_VFX_STEM, stem)
        rid = zlib.crc32(stem + b".vfx") & 0xFFFFFFFF
        last = zlib.crc32(b"ds2united curse icon " + stem) & 0xFFFFFFFF
        vs = vs[:16] + struct.pack('<4I', rid, rid, rid, last) + vs[32:]
        vd = bytearray(vdata)
        vd[0:16] = stem + bytes(16 - len(stem))   # its own name (a 16-byte field)
        assert len(tname) <= 15
        vd[0x80:0x90] = tname + bytes(16 - len(tname))   # the texture it draws (a 16-byte field)
        out_assets.append((vs, raw_pieces(bytes(vd))))
        ids.append((curse, rid, last))
    # the control (0.202): the game's own alert icon effect, untouched but for its id, with its own
    # texture as it is: it shows that the effect draws in a level where ours are put
    cstem = b"ds2u_crs_ctl"
    cs = shdr_renamed(vshdr, DONOR_VFX_STEM, cstem)
    crid = zlib.crc32(cstem + b".vfx") & 0xFFFFFFFF
    clast = zlib.crc32(b"ds2united curse icon " + cstem) & 0xFFFFFFFF
    cs = cs[:16] + struct.pack('<4I', crid, crid, crid, clast) + cs[32:]
    out_assets.append((th[0], raw_pieces(th[1])))
    out_assets.append((td[0], raw_pieces(td[1])))
    out_assets.append((cs, raw_pieces(vdata)))
    ids.append(("control", crid, clast))
    data = pkg.frame(out_assets)
    pkg.validate(data)
    back = pkg.group(pkg.records(data))
    assert len(back) == len(out_assets) == 42
    a.out.write_bytes(data)
    print("%s: %d effects and %d textures, %d bytes" % (a.out, len(CURSES), len(CURSES), len(data)))
    for curse, rid, last in ids: print("  %-13s %08X-%08X-%08X-%08X" % (curse, rid, rid, rid, last))
    if a.ids:
        lines = ["// Generated by tools/build_curse_icon_package.py: the curse icon effects in randomizer\\ds2coop_curse_icons.str,",
                 "// in survival_curses order (Frail .. Regeneration): their effect GUIDs; [13] the control (the game's alert icon).", "#pragma once", "#include <cstdint>",
                 "namespace curse_icons {", "constexpr uint32_t kEffects[14][4] = {"]
        for curse, rid, last in ids: lines.append("    {0x%08X, 0x%08X, 0x%08X, 0x%08X},   // %s" % (rid, rid, rid, last, curse))
        lines += ["};", "}  // namespace curse_icons", ""]
        a.ids.write_text("\n".join(lines))


if __name__ == "__main__":
    main()
