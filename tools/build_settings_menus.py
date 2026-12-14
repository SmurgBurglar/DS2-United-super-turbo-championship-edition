"""Add native Visuals and Controls rows to local Dead Space 2 streams.

Run with --game pointing to the installed game. The generated streams contain
local game data and belong in its randomizer directory.
"""
import argparse
import struct
import sys
from pathlib import Path

import apx_edit as ax
import frontend_str as fs
import mp20_third_row as apt_ops

# (stock rows, template row, added rows, list, insert at): settings pages need a
# native value field in the template; the Options lists (0.1.3.375: the Extra
# entry) are plain button rows with a tighter pitch. "insert at" is the row
# position the added clips take on screen (None: after the last row); the clips
# keep their names, m<stock>.., so the plugin maps row positions to clips
# (settings/native_menu.inc, kVisualsClips, kControlsClips).
# Layout v4 (0.1.3.399): Visuals' two clips sit under Resolution (row 1), so
# the game's button clips m4/m5 hold Custom Render Settings and Brightness and
# Fullscreen / Graphic Quality get value clips; Controls gets three clips above
# Change Controls (row 7) for Aimed Quick Turn, Quick Turn Button and UI Button
# Prompts. Layout v3 (0.1.3.375): Visuals' clips at the bottom, Controls stock;
# built when v4 cannot be, so the Extra entry never goes missing.
# Layout v5 (0.1.3.401): as v4, but Controls' three clips go after Change Controls
# (appended): moving the game's Change Controls row crashed the game at boot (its
# action is registered by the row's address; native_menu.inc, kControlsClips).
LAYOUTS = [
    ("DS2United:settings-rows-v5", {
        "pc06videohuman.apx": (7, "m3", 2, False, 1),
        "pc07controlshuman.apx": (8, "m6", 3, False, None),
    }),
    ("DS2United:settings-rows-v3", {
        "pc06videohuman.apx": (7, "m3", 2, False, None),
    }),
]
MOVIES = LAYOUTS[0][1]
# Each Options list lives in one stream only: fe04 in frontend, sp19 in global_assets.
OPTION_LISTS = {
    "fe04options.apx": (3, "m2", 1, True, None),
    "sp19options.apx": (4, "m3", 1, True, None),
}
MARKER = LAYOUTS[0][0]
OK_FILE = "ds2settings2_extra.ok"   # the plugin adds the Extra entry only when this exists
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


def extend_movie(data, stock_rows, template, extra_rows, option_list=False, insert_at=None, marker=None):
    marker = marker or MARKER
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
    if not right_field and not option_list:
        raise ValueError("row template has no native value field")
    last = named[f"m{stock_rows - 1}"]
    previous = named[f"m{stock_rows - 2}"]
    bottom = apt.f32(last + 36)
    pitch = bottom - apt.f32(previous + 36)
    if not (35 <= pitch <= 50 if option_list else 50 <= pitch <= 65):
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

    if insert_at is not None and not 0 < insert_at < stock_rows:
        raise ValueError(f"cannot insert rows at {insert_at}")
    # v4: the added clips take the places of rows insert_at.., those rows and the
    # ones below them move down by the added rows (placements with a position).
    slot_y = (lambda i: bottom + pitch * (i + 1)) if insert_at is None else (
        lambda i, top=apt.f32(named[f"m{insert_at}"] + 36): top + pitch * i)
    moved_depths = set() if insert_at is None else {
        apt.i32(named[f"m{row}"] + 8) for row in range(insert_at, stock_rows)}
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
                    shifted_y = apt.f32(item + 36) + slot_y(i) - donor_y
                    struct.pack_into("<f", place, 36, shifted_y)
                updated.append(apt.alloc(bytes(place)))
        if updated != original:
            frames[frame_number] = (len(updated), apt.alloc(struct.pack(f"<{len(updated)}I", *updated)))
    if not visible_animation:
        raise ValueError("the row template has no visibility animation")
    if moved_depths:
        # after the copies, which take the donor's own (unmoved) positions
        moved = 0
        for _, item in placements:
            if apt.i32(item + 8) in moved_depths and apt.u32(item + 4) & 4:
                struct.pack_into("<f", apt.d, item + 36, apt.f32(item + 36) + extra_rows * pitch)
                moved += 1
        if moved < len(moved_depths):
            raise ValueError("the rows to move down have no positions")
    apt.set_frames(menu, frames)
    init = extend_init(apt, cons, stock_rows, extra_rows)
    apt.string(marker)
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


def patch_stream(data, lists_wanted, movies=None, marker=None):
    movies = MOVIES if movies is None else movies
    marker = marker or MARKER
    assets = fs.group(fs.records(data))
    patched = set()
    every = {**movies, **OPTION_LISTS}
    for i, (header, pieces) in enumerate(assets):
        name, kind = fs.names(header)
        if kind != "APX" or name not in every:
            continue
        movie = extend_movie(fs.payload(pieces, fs.declared(header)), *every[name], marker=marker)
        assets[i] = fs.with_declared(header, len(movie)), fs.rpak(movie)
        patched.add(name)
    if not movies.keys() <= patched:
        raise ValueError(f"settings movies missing: {movies.keys() - patched}")
    if not lists_wanted <= patched:
        raise ValueError(f"options lists missing: {lists_wanted - patched}")
    out = fs.frame(assets)
    fs.validate(out)
    for movie in fs.find_assets(out, {(name, "APX") for name in patched}).values():
        if marker.encode("ascii") not in movie:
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
    frontend_list, global_list = {"fe04options.apx"}, {"sp19options.apx"}
    variants = [("frontend", fs.FRONTEND, None, frontend_list), ("global", GLOBAL, None, global_list),
                ("frontend_red", None, "ds2coop_frontend.str", frontend_list),
                ("frontend_stock", None, "ds2coop_frontend_stock.str", frontend_list),
                ("global_red", None, "ds2coop_global_assets.str", global_list)]
    ok_path = folder / OK_FILE
    if not args.check and ok_path.exists():
        ok_path.unlink()   # written again only when every stream below was built
    outputs, marker = {}, None
    for index, (layout_marker, movies) in enumerate(LAYOUTS):
        try:
            outputs = {}
            for name, archive_name, source_name, lists_wanted in variants:
                if source_name and not (folder / source_name).is_file():
                    continue
                original = (folder / source_name).read_bytes() if source_name else archived(args.game, archive_name)
                out = patch_stream(original, lists_wanted, movies, layout_marker)
                print(f"settings menus {name} ({layout_marker[-2:]}): {len(original)} -> {len(out)} bytes")
                outputs[name] = out
            marker = layout_marker
            break
        except Exception as error:   # any failure of v4 leaves the v3 layout
            if index == len(LAYOUTS) - 1:
                raise
            print(f"settings menus: layout {layout_marker[-2:]} not built ({error}); trying the next one")
    if not args.check:
        folder.mkdir(exist_ok=True)
        for name, out in outputs.items():
            path = folder / f"ds2settings2_{name}.str"
            temp = path.with_suffix(".tmp")
            temp.write_bytes(out)
            temp.replace(path)
        ok_path.write_text(marker + "\n", encoding="ascii")


def build_fonts(game, check):
    """0.1.3.420: the fonts copy (tools/build_text_assets.py) is built here too. update_ds2united.ps1
    runs this tool from the unpacked zip, but an older copy of the script (one that predates its
    "Game fonts" step) left randomizer\\ds2coop_text_assets.str unbuilt in 0.1.3.419 ("game fonts:
    missing"). A failure here is printed and keeps the stock fonts."""
    try:
        import build_text_assets as ta
        data, toc, report, _ = ta.build(ta.archived(game, ta.STOCK_STR), ta.archived(game, ta.STOCK_TOC))
        for line in report:
            print("text assets: " + line)
        if check:
            return
        folder = game / "randomizer"
        folder.mkdir(exist_ok=True)
        for suffix, body in ((".str", data), (".toc", toc)):
            path = folder / (ta.OUT_STEM + suffix)
            temp = path.with_suffix(suffix + ".tmp")
            temp.write_bytes(body)
            temp.replace(path)
            print("text assets: wrote %s" % path)
    except BaseException as error:   # SystemExit included: the menus' result stands either way
        print("text assets: not built (%s); the game keeps its stock fonts" % error)


if __name__ == "__main__":
    _args = sys.argv[1:]
    try:
        main()
    finally:
        if "--game" in _args and _args.index("--game") + 1 < len(_args):
            build_fonts(Path(_args[_args.index("--game") + 1]), "--check" in _args)
