"""Add native Visuals and Controls rows to local Dead Space 2 streams.

Run with --game pointing to the installed game. The generated streams contain
local game data and belong in its randomizer directory.
"""
import argparse
import struct
from pathlib import Path

import apx_edit as ax
import frontend_str as fs
import mp20_third_row as apt_ops

MOVIES = {
    "pc06videohuman.apx": (7, "m3", 2),
    "pc07controlshuman.apx": (8, "m6", 3),
}
MARKER = "DS2United:settings-rows-v2"
GLOBAL = r"global_assets\global_assets.str"


def extend_init(apt, cons, stock_rows, extra_rows):
    frame = apt.frames_of(apt.movie)[0]
    (item,) = [item for item in apt.items_of(frame)
               if apt.u32(item) == 1 and apt.d[apt.u32(item + 4)] == 0x88]
    start = apt.u32(item + 4)
    pool_count, pool_start = struct.unpack_from("<II", apt.d, (start + 4) & ~3)
    pool = struct.unpack_from(f"<{pool_count}I", apt.d, pool_start)
    definition, body, size = apt_ops.function_named(apt, start, "InitMenu")
    operations = apt_ops.decode_body(apt, cons, pool, body, size)
    pushes = [(at, pointer, entries) for at, op, operand in operations if op == "PushData"
              for pointer, entries in (operand,)]
    array = next(index for index, (_, _, entries) in enumerate(pushes)
                 if entries[0][1] == ("name", "mMenuArray"))
    (_, first, head), (insert, _, _) = pushes[array:array + 2]
    if [entry[1] for entry in head] != [
            ("name", "mMenuArray"), ("reg", 1), ("name", f"m{stock_rows - 1}")]:
        raise ValueError("unexpected InitMenu row array")
    count = pushes[array + stock_rows][2]
    if len(count) != 1 or count[0][1] != ("int", stock_rows):
        raise ValueError("unexpected InitMenu row count")

    highest = cons.add(apt_ops.STRING, f"m{stock_rows + extra_rows - 1}")
    struct.pack_into("<I", apt.d, first + 8, highest)
    cons.items[count[0][0]] = [apt_ops.INT, stock_rows + extra_rows]
    extra_code = bytearray()
    names = [cons.add(apt_ops.STRING, f"m{index}")
             for index in range(stock_rows + extra_rows - 2, stock_rows - 1, -1)]
    for entry in (*names, head[-1][0]):
        register = cons.add(apt_ops.REGISTER, 1)
        operands = apt.alloc(struct.pack("<II", register, entry))
        extra_code.append(0x96)
        extra_code.extend(bytes((-(insert + len(extra_code))) % 4))
        extra_code.extend(struct.pack("<II", 2, operands))
        extra_code.append(0x4E)
    if len(extra_code) % 4:
        raise ValueError("InitMenu insertion changes action alignment")

    def check_jump(at, op, operand):
        if op in (0x99, 0x9D):
            target = operand + 4 + apt.i32(operand)
            if (at < insert) != (target < insert):
                raise ValueError(f"jump at {at:#x} crosses the inserted rows")

    end = apt_ops.walk_stream(apt.d, start, None, check_jump)
    apt.put(((definition + 4) & ~3) + 12, size + len(extra_code))
    relocated = bytes(apt.d[start:insert]) + extra_code + apt.d[insert:end]
    apt.put(item + 4, apt.alloc(relocated))
    apt_ops.renumber(apt, cons)
    return apt.u32(item + 4)


def extend_movie(data, stock_rows, template, extra_rows):
    chunks = ax.parse_apx(data)
    ia, ic = ax.chunk(chunks, b"apti"), ax.chunk(chunks, b"cons")
    apt = ax.Apt(chunks[ia][1], chunks[ic][1])
    cons = apt_ops.Cons(chunks[ic][1])
    geos = {gid for gid, _ in ax.parse_rubi(chunks[ax.chunk(chunks, b"rubi")][1])}
    baseline = set(apt.check(geos))
    wanted = {f"m{i}" for i in range(stock_rows)}
    matches = []
    for character in apt.char_table():
        if not character or apt.type_of(character) != 5:
            continue
        named = {apt.s(apt.u32(item + 52)): item
                 for frame, item in apt_ops.placements(apt, character)
                 if frame == 0 and apt.u32(item + 52)}
        if wanted <= named.keys():
            matches.append((character, named))
    if len(matches) != 1:
        raise ValueError("expected one settings menu sprite")
    menu, named = matches[0]
    frames = apt.frames_of(menu)
    placements = apt_ops.placements(apt, menu)
    used_depths = {apt.i32(item + 8) for _, item in placements}
    source = named[template]
    right_field = any(apt.u32(item + 52) and apt.s(apt.u32(item + 52)) == "DisplayValue"
                      for _, item in apt_ops.placements(apt, apt.sprite(apt.i32(source + 12))))
    if not right_field:
        raise ValueError("row template has no native value field")
    last = named[f"m{stock_rows - 1}"]
    previous = named[f"m{stock_rows - 2}"]
    bottom = apt.f32(last + 36)
    pitch = bottom - apt.f32(previous + 36)
    if not 50 <= pitch <= 65:
        raise ValueError(f"unexpected row pitch {pitch}")

    # Move the footer and its native button animations, then make room above
    # and below the taller panel by lifting its level1 clip.
    footer = {apt.i32(item + 8) for name, item in named.items()
              if name == "bottomBracket" or name.startswith("btn_")}
    for _, item in placements:
        if apt.i32(item + 8) in footer and apt.u32(item + 4) & 4:
            struct.pack_into("<f", apt.d, item + 36, apt.f32(item + 36) + extra_rows * pitch)
    (level_depth,) = {apt.i32(item + 8) for _, item in apt_ops.placements(apt, apt.movie)
                      if apt.u32(item + 52) and apt.s(apt.u32(item + 52)) == "level1"}
    for _, item in apt_ops.placements(apt, apt.movie):
        if apt.i32(item + 8) == level_depth and apt.u32(item + 4) & 4:
            struct.pack_into("<f", apt.d, item + 36, apt.f32(item + 36) - extra_rows * pitch / 2)

    depths = [depth for depth in range(apt.i32(last + 8) + 1, apt.i32(previous + 8))
              if depth not in used_depths][:extra_rows]
    if len(depths) != extra_rows:
        raise ValueError("the settings row layer has no free depths")
    donor_depth = apt.i32(source + 8)
    donor_y = apt.f32(source + 36)
    visible_animation = False
    for frame_number, frame in enumerate(frames):
        original = apt.items_of(frame)
        updated = []
        for item in original:
            updated.append(item)
            if apt.u32(item) != 3 or apt.i32(item + 8) != donor_depth:
                continue
            # The stock rows begin transparent. Copy the donor's later color
            # updates as well as its initial place, including its hover layer.
            flags = apt.u32(item + 4)
            visible_animation |= frame_number > 0 and bool(flags & 8)
            for i, depth in enumerate(depths):
                name = f"m{stock_rows + i}" if flags & 0x20 else None
                place = bytearray(apt.place_copy(item, name=name))
                struct.pack_into("<i", place, 8, depth)
                if flags & 4:
                    shifted_y = apt.f32(item + 36) + bottom + pitch * (i + 1) - donor_y
                    struct.pack_into("<f", place, 36, shifted_y)
                updated.append(apt.alloc(bytes(place)))
        if updated != original:
            frames[frame_number] = (len(updated), apt.alloc(struct.pack(f"<{len(updated)}I", *updated)))
    if not visible_animation:
        raise ValueError("the row template has no visibility animation")
    apt.set_frames(menu, frames)
    init = extend_init(apt, cons, stock_rows, extra_rows)
    apt.string(MARKER)
    problems = set(apt.check(geos)) - baseline
    if problems:
        raise ValueError(f"invalid settings movie: {sorted(problems)[:4]}")
    chunks[ia] = (b"apti", bytes(apt.d))
    cons_bytes = cons.build()[0]
    chunks[ic] = (b"cons", cons_bytes)
    reparsed = apt_ops.Cons(cons_bytes)
    pool_count, pool_start = struct.unpack_from("<II", apt.d, (init + 4) & ~3)
    pool = struct.unpack_from(f"<{pool_count}I", apt.d, pool_start)
    _, body, size = apt_ops.function_named(apt, init, "InitMenu")
    ops = apt_ops.decode_body(apt, reparsed, pool, body, size)
    clips = [value for _, op, arg in ops if op == "PushData"
             for _, (kind, value) in arg[1]
             if kind in ("name", "str") and value.startswith("m") and value[1:].isdigit()]
    if clips != [f"m{i}" for i in reversed(range(stock_rows + extra_rows))]:
        raise ValueError(f"invalid InitMenu clip order: {clips}")
    return ax.build_apx(chunks)


def patch_stream(data):
    assets = fs.group(fs.records(data))
    patched = set()
    for i, (header, pieces) in enumerate(assets):
        name, kind = fs.names(header)
        if kind != "APX" or name not in MOVIES:
            continue
        movie = extend_movie(fs.payload(pieces, fs.declared(header)), *MOVIES[name])
        assets[i] = fs.with_declared(header, len(movie)), fs.rpak(movie)
        patched.add(name)
    if patched != MOVIES.keys():
        raise ValueError(f"settings movies missing: {MOVIES.keys() - patched}")
    out = fs.frame(assets)
    fs.validate(out)
    for movie in fs.find_assets(out, {(name, "APX") for name in MOVIES}).values():
        if MARKER.encode("ascii") not in movie:
            raise ValueError("settings marker lost during stream build")
    return out


def archived(game, path):
    for archive in sorted(game.glob("DS2DAT*.DAT")):
        try:
            return fs.big_entry(archive, path)
        except SystemExit as error:
            if " holds no " not in str(error):
                raise
    raise ValueError(f"{path} was not found in the local game archives")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", required=True, type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    folder = args.game / "randomizer"
    variants = [("frontend", fs.FRONTEND, None), ("global", GLOBAL, None),
                ("frontend_red", None, "ds2coop_frontend.str"),
                ("frontend_stock", None, "ds2coop_frontend_stock.str"),
                ("global_red", None, "ds2coop_global_assets.str")]
    outputs = {}
    for name, archive_name, source_name in variants:
        if source_name and not (folder / source_name).is_file():
            continue
        original = (folder / source_name).read_bytes() if source_name else archived(args.game, archive_name)
        out = patch_stream(original)
        print(f"settings menus {name}: {len(original)} -> {len(out)} bytes")
        outputs[name] = out
    if not args.check:
        folder.mkdir(exist_ok=True)
        for name, out in outputs.items():
            path = folder / f"ds2settings2_{name}.str"
            temp = path.with_suffix(".tmp")
            temp.write_bytes(out)
            temp.replace(path)


if __name__ == "__main__":
    main()
