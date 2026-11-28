"""Build randomizer/ds2coop_marker.str: the main menu's Marker alone, for the debug menu's TEST tab.

The source is the frontend stream (randomizer/ds2coop_frontend.str, or the stock frontend.str).
Loading that whole stream in a level (0.180) put the title screen's 428 objects into the level:
its lighting made the game fullbright, and going back to the main menu crashed with the scene held.
This copy keeps every resource record byte for byte, except:
  - the SimGroup keeps one instance, the Marker (ScriptableProp, index 191 in the 0.180 frontend,
    GUID 58CB6A5A-054D0F28-324E4559-58343632), under a GUID of its own (NEW_GUID), so it can never
    meet the title screen's own Marker; the other instances are dropped (as tools/build_isolated_pool
    does: the instance table is shortened, every offset table stays in place);
  - the title screen's lighting (LightTOC), its script (LUA, VariableDictionary) and its UI movies
    and components (APX, UIC) are left out.
The SimGroup is written as raw (TADS) pieces, so no RefPack compressor is needed.

    build_marker_package.py SOURCE.str OUT.str
"""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from ds2_assets import simgroup  # noqa: E402

BLOCK = 0x20000
HEADER = b'3slo\x0c\x00\x00\x00\x02\x00\x03\x01'
RAW_PIECE = 129024
MARKER_GUID = (0x58CB6A5A, 0x054D0F28, 0x324E4559, 0x58343632)
NEW_GUID = (0x58CB6A5A, 0x054D0F28, 0x324E4559, 0x314B524D)   # last word "MRK1"
DROP_TYPES = {"LightTOC", "LUA", "VariableDictionary", "APX", "UIC"}
# 0.184: the group's own identity. The SimGroup header +0x2C is the hash (hash33 below) of the
# group GUID that names its asset ({36C8ABEC-EFCE-21D3-5752-454445323034}, words 36C8ABEC 21D3EFCE
# 44455257 34303245), and every instance record keeps the hash of its own GUID at +0x1C. 0.183
# changed the Marker's GUID but kept both hashes: the game registered it under the title screen
# Marker's hash (the spawn by the new GUID found nothing), and the title screen, loaded with the
# copy still registered under its group and Marker hashes, crashed in the SimManager registration
# (0x0077757D: the hash found, no record of that stream: null + 0x40). Now both are new.
OLD_GROUP_NAME = b"{36C8ABEC-EFCE-21D3-5752-454445323034}"
NEW_GROUP_NAME = b"{36C8ABEC-EFCE-21D3-5752-45444D524B31}"
NEW_GROUP_WORDS = (0x36C8ABEC, 0x21D3EFCE, 0x44455257, 0x314B524D)


def hash33(words):
    """The SimManager's GUID hash (0x00776310): h = h * 33 + word over the four words."""
    h = 0
    for w in words:
        h = (h * 33 + w) & 0xFFFFFFFF
    return h


def refpack_decompress(data):
    # EA RefPack (the stream's kapR pieces), as tools/build_arenas.py reads them
    p = 0
    flags = data[0]
    if data[1] != 0xFB:
        raise ValueError("no RefPack header")
    p = 2
    if flags & 0x80:
        size = int.from_bytes(data[p:p + 4], "big"); p += 4
    else:
        size = int.from_bytes(data[p:p + 3], "big"); p += 3
    out = bytearray()
    while p < len(data):
        b0 = data[p]
        if b0 < 0x80:
            b1 = data[p + 1]; p += 2
            lit = b0 & 3; ln = ((b0 >> 2) & 7) + 3; dist = ((b0 & 0x60) << 3) + b1 + 1
        elif b0 < 0xC0:
            b1, b2 = data[p + 1], data[p + 2]; p += 3
            lit = b1 >> 6; ln = (b0 & 0x3F) + 4; dist = ((b1 & 0x3F) << 8) + b2 + 1
        elif b0 < 0xE0:
            b1, b2, b3 = data[p + 1], data[p + 2], data[p + 3]; p += 4
            lit = b0 & 3; ln = ((b0 & 0x0C) << 6) + b3 + 5; dist = ((b0 & 0x10) << 12) + (b1 << 8) + b2 + 1
        elif b0 < 0xFC:
            p += 1; lit = ((b0 & 0x1F) << 2) + 4; ln = 0; dist = 0
        else:
            p += 1; lit = b0 & 3; ln = 0; dist = 0
        out += data[p:p + lit]; p += lit
        if ln:
            s = len(out) - dist
            for i in range(ln):
                out.append(out[s + i])
        if b0 >= 0xFC:
            break
    if len(out) != size:
        raise ValueError("RefPack size %d, header says %d" % (len(out), size))
    return bytes(out)


def records(data):
    if data[:12] != HEADER:
        raise ValueError("not a PC stream (header)")
    off, out = 12, []
    while off + 8 <= len(data):
        tag, size = struct.unpack_from('<4sI', data, off)
        if size < 8 or off + size > len(data):
            raise ValueError('bad record at %#x' % off)
        out.append((tag, data[off + 8:off + size]))
        off += size
    return out


def group(recs):
    assets, cur = [], None
    for tag, body in recs:
        if tag == b'LLIF':
            continue
        if tag != b'COHS':
            raise ValueError('unexpected tag %r' % tag)
        if body[:4] == b'RDHS':
            cur = [body, []]
            assets.append(cur)
        elif cur is None:
            raise ValueError('payload before the first header')
        else:
            cur[1].append(body)
    return assets


def kind(shdr):
    parts = shdr[36:].split(b'\x00')
    return parts[0].decode('latin1'), parts[2].decode('latin1')


def declared(shdr):
    return struct.unpack_from('<I', shdr, 32)[0]


def payload(bodies, size):
    out = bytearray()
    for b in bodies:
        if b[:4] == b'kapR':
            n = struct.unpack_from('<I', b, 4)[0]
            out += refpack_decompress(b[8:8 + n])
        elif b[:4] == b'TADS':
            out += b[4:]
        else:
            raise ValueError('unknown payload kind %r' % b[:4])
    return bytes(out[:size])


def frame(assets):
    out = bytearray(HEADER)

    def fill():
        rem = (-len(out)) % BLOCK
        if rem:
            if rem < 8:
                raise ValueError('no room for a fill header')
            out.extend(struct.pack('<4sI', b'LLIF', rem))
            out.extend(bytes(rem - 8))

    def put(body):
        size = 8 + len(body)
        if size > BLOCK:
            raise ValueError('record of %d bytes cannot fit a block' % size)
        rem = BLOCK - len(out) % BLOCK
        if size > rem or 0 < rem - size < 8:
            fill()
        out.extend(struct.pack('<4sI', b'COHS', size))
        out.extend(body)

    for shdr, bodies in assets:
        put(shdr)
        for b in bodies:
            put(b)
    fill()
    return bytes(out)


def validate(data):
    if data[:12] != HEADER or len(data) % BLOCK:
        raise ValueError('header or length')
    off = 12
    while off < len(data):
        tag, size = struct.unpack_from('<4sI', data, off)
        if tag not in (b'COHS', b'LLIF') or size < 8:
            raise ValueError('bad record at %#x' % off)
        if off // BLOCK != (off + size - 1) // BLOCK:
            raise ValueError('record crosses a block at %#x' % off)
        off += size


def marker_only(data):
    entities, base = simgroup(data)
    hits = [e for e in entities if tuple(struct.unpack_from('<4I', data, e["offset"] + 12)) == MARKER_GUID]
    if len(hits) != 1:
        raise ValueError("the Marker (%08X-...) is not in this SimGroup exactly once" % MARKER_GUID[0])
    marker = hits[0]
    if marker["spawn_flags"] != 0:
        raise ValueError("the Marker has spawn flags %d" % marker["spawn_flags"])
    start = struct.unpack_from('<I', data, 12)[0]
    end = start + len(entities) * 68
    out = bytearray(data)
    out[start:end] = bytes(end - start)
    out[start:start + 68] = data[marker["offset"]:marker["offset"] + 68]
    struct.pack_into('<4I', out, start + 12, *NEW_GUID)
    if struct.unpack_from('<I', data, marker["offset"] + 0x1C)[0] != hash33(MARKER_GUID):
        raise ValueError("the Marker's record holds no GUID hash at +0x1C")
    struct.pack_into('<I', out, start + 0x1C, hash33(NEW_GUID))
    if struct.unpack_from('<I', data, 0x2C)[0] != hash33((0x36C8ABEC, 0x21D3EFCE, 0x44455257, 0x34303245)):
        raise ValueError("the SimGroup header holds no group hash at +0x2C")
    struct.pack_into('<I', out, 0x2C, hash33(NEW_GROUP_WORDS))
    struct.pack_into('<H', out, 0x16, 1)
    kept, new_base = simgroup(bytes(out))
    if len(kept) != 1 or new_base != base or out[base:] != data[base:]:
        raise ValueError("SimGroup round trip failed")
    return bytes(out), marker["index"], len(entities)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    src, dst = Path(sys.argv[1]), Path(sys.argv[2])
    assets = group(records(src.read_bytes()))
    kept, dropped, simgroups = [], {}, 0
    for shdr, bodies in assets:
        name, typ = kind(shdr)
        if typ in DROP_TYPES:
            dropped[typ] = dropped.get(typ, 0) + 1
            continue
        if typ == "SimGroup":
            simgroups += 1
            if OLD_GROUP_NAME not in shdr:
                raise SystemExit("the SimGroup is not %s" % OLD_GROUP_NAME.decode())
            shdr = shdr.replace(OLD_GROUP_NAME, NEW_GROUP_NAME)
            data = payload(bodies, declared(shdr))
            new, index, total = marker_only(data)
            bodies = [b'TADS' + new[i:i + RAW_PIECE] for i in range(0, len(new), RAW_PIECE)]
            print("SimGroup %s -> %s: %d instances -> the Marker alone (was index %d), GUID %08X-%08X-%08X-%08X (hash %08X), group hash %08X" % (name, NEW_GROUP_NAME.decode(), total, index, *NEW_GUID, hash33(NEW_GUID), hash33(NEW_GROUP_WORDS)))
        kept.append((shdr, bodies))
    if simgroups != 1:
        raise SystemExit("expected one SimGroup, found %d" % simgroups)
    out = frame(kept)
    validate(out)
    # read back: the SimGroup holds the Marker alone
    back = [a for a in group(records(out)) if kind(a[0])[1] == "SimGroup"]
    ents, _ = simgroup(payload(back[0][1], declared(back[0][0])))
    sg = payload(back[0][1], declared(back[0][0]))
    assert NEW_GROUP_NAME in back[0][0] and struct.unpack_from('<I', sg, 0x2C)[0] == hash33(NEW_GROUP_WORDS)
    assert struct.unpack_from('<I', sg, ents[0]["offset"] + 0x1C)[0] == hash33(NEW_GUID)
    assert len(ents) == 1 and tuple(struct.unpack_from('<4I', payload(back[0][1], declared(back[0][0])), ents[0]["offset"] + 12)) == NEW_GUID
    dst.write_bytes(out)
    print("dropped:", dropped)
    print("kept %d of %d assets; %s: %d bytes" % (len(kept), len(assets), dst, len(out)))


if __name__ == "__main__":
    main()
