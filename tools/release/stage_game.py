"""Stage the complete game in a fresh RomFS without touching developer files."""
import argparse
import math
from pathlib import Path
import shutil
import struct

ZONES = (1000, 1100, 1200, 1300, 2000, 2100, 2200, 2300, 3000, 3100, 3200, 3300,
         4000, 4100, 4200, 4300, 5000, 5100, 5200, 5300, 6000, 8000, 9000, 9100,
         9200, 10000, 10100, 11000, 11100, 11200, 12000, 12100, 13000, 13100,
         13200, 17000, 20000)
GROUPS = set("""animprops audio boss butterfly chars clerks cogbldg cogdo estate
factory fishing golf interiors level minigames mint props racing stage suit toon zones""".split())
FORMATS = set(""".gph .tta .ttm .jnt .ttc .tlf .tz .tmap .tsnd .box .tcb .tlv .ttx .tmz
.pts .kkd .trc .tcp .tsp .tsb .tap .thq .ttp .bcfnt""".split())
TABLES = set("""boss/ceo_scene.bin boss/cfo_npcs.bin boss/cj_npcs.bin boss/cj_scene.bin
boss/vp_npcs.bin boss/vp_scene.bin cogbldg/suit_exterior.bin cogdo/maze_cells.bin
cogdo/maze_coolers.bin cogdo/points.bin cogdo/shop_owners.bin estate/estate_spec.bin
factory/level_spec.bin mint/room_spec.bin stage/room_spec.bin""".split())
BOOT = {"audio/ttc_nbrhood.tsnd", "ttc_sz.ttm", "fonts/impress.bcfnt", "fonts/mickey.bcfnt"}
ANCHORS = {f"boss/{boss}_lobby_anchor.txt" for boss in ("ceo", "cfo", "cj", "vp")}
# GolfGlobals.HoleInfo ids. source/world/golf.cpp loads both files for the hole id the AI
# sends, and bake_golf.py / bake_golf_physics.py write one pair per id.
GOLF_HOLES = range(36)
GOLF_HOLE = ("golf/hole_{}.ttm", "golf/hole_{}.gph")
GOLF_EQUIPMENT = {"golf/golf_cart3.ttm"}
GPH = struct.Struct("<4sHHI")
GPH_TRIANGLE = struct.Struct("<9fB3x")
# golf_logic.cpp Physics::load refuses more triangles, and golf_logic.h Surface lists the
# surfaces a GPH triangle may carry (grass, hard, cup, slick).
GPH_MAX_TRIANGLES = 20000
GPH_SURFACES = {0, 2, 3, 4}
# CountryClubManagerAI.CountryClubId2Layouts.
CLUB_LAYOUTS = {10500: (0, 1, 2), 10600: (3, 4, 5), 10700: (6, 7, 8)}
# CountryClubRoomSpecs.BossbotCountryClubRoomId2RoomName for the rooms the layouts use.
CLUB_ROOM_NAMES = {0: "BossbotCountryClubEntrance_Action00", 2: "BossbotCountryClubTeeOffRoom_Action00",
                   4: "BossbotCountryClubFairwayRoom_Battle00", 5: "BossbotCountryClubMazeRoom_Battle00",
                   6: "BossbotCountryClubMazeRoom_Battle01", 7: "BossbotCountryClubMazeRoom_Battle02",
                   9: "BossbotCountryClubGreenRoom_Action00", 17: "BossbotCountryClubKartRoom_Battle00",
                   18: "BossbotCountryClubPresidentRoom_Battle00", 22: "BossbotCountryClubTeeOffRoom_Action01",
                   32: "BossbotCountryClubTeeOffRoom_Action02", 29: "BossbotCountryClubGreenRoom_Action01",
                   39: "BossbotCountryClubGreenRoom_Action02"}
# The room ids of each floor. CountryClubLayout ends with countryClubLayouts = testLayout,
# so layouts 0-2, 3-5 and 6-8 are ClubLayout3_0, ClubLayout6_0 and ClubLayout9_0. This
# table, not the floor file, decides which floors need which hedge maze.
_CLUB3 = ((0, 2, 5, 9, 17), (0, 2, 4, 9, 17), (0, 2, 5, 9, 18))
_CLUB6 = ((0, 22, 4, 29, 17), (0, 22, 5, 29, 17), (0, 22, 6, 29, 17), (0, 22, 5, 29, 17),
          (0, 22, 6, 29, 17), (0, 22, 5, 29, 18))
_CLUB9 = ((0, 32, 4, 39, 17), (0, 32, 5, 39, 17), (0, 32, 6, 39, 17), (0, 32, 7, 39, 17),
          (0, 32, 5, 39, 17), (0, 32, 6, 39, 17), (0, 32, 7, 39, 17), (0, 32, 7, 39, 17),
          (0, 32, 6, 39, 18))
CLUB_FLOOR_ROOMS = (_CLUB3,) * 3 + (_CLUB6,) * 3 + (_CLUB9,) * 3
CLUB_FLOORS = tuple(len(floors) for floors in CLUB_FLOOR_ROOMS)
# The country club rooms with a DistributedMaze entity: the section count, the removable
# hedge blocks in collision variant order and the dead-end hint count bake_level.maze_parts
# writes for each (level_games.cpp loadMaze).
MAZE_BLOCKS = ("HedgeBlock_0_1", "HedgeBlock_0_2", "HedgeBlock_1_3", "HedgeBlock_2_3")
MAZE_ROOMS = {"BossbotCountryClubMazeRoom_Battle00": (1, (), 7),
              "BossbotCountryClubMazeRoom_Battle01": (2, (), 14),
              "BossbotCountryClubMazeRoom_Battle02": (4, MAZE_BLOCKS, 28)}
TLF = struct.Struct("<4sHHIHHHHIIIIIII")
TLF_PIECE = struct.Struct("<48sHBBhH12f3f3f")
TLF_DOOR = struct.Struct("<HH12f")
TLF_TRI = struct.Struct("<HH9f")
# level.h kMaxDoorFrames: Level::loadFloor keeps at most this many door frames.
TLF_MAX_DOORS = 32
TMZ = struct.Struct("<4sHBB")
TMZ_SECTION = struct.Struct("<12f")
TMZ_BLOCK = struct.Struct("<16s12f")
TMZ_POINTS = struct.Struct("<3f3fHH")
TMZ_HINT = struct.Struct("<3f")
# collision.cpp Header and CollisionWorld::adopt.
TTC = struct.Struct("<4sHH2ffHH4I6f8I")
TTC_TRI, TTC_CAP, TTC_PLANE, TTC_TRIGGER = 56, 32, 20, 100


def assets(root, boot=False):
    if root.is_symlink() or not root.is_dir():
        raise ValueError(f"expected asset directory: {root}")
    files = {}
    for path in sorted(root.rglob("*")):
        rel = path.relative_to(root)
        if path.is_symlink():
            raise ValueError(f"unexpected symlink: {path}")
        if path.is_dir() or path.suffix in {".json", ".paths"} or path.name == ".DS_Store":
            continue
        if {"before", "repeat", "battle-only-test"}.intersection(rel.parts):
            continue
        if not boot and (rel.parts[0] not in GROUPS or "data" in rel.parts):
            raise ValueError(f"unexpected asset group: {rel}")
        if path.suffix not in FORMATS and rel.as_posix() not in ANCHORS | TABLES:
            raise ValueError(f"unexpected asset: {rel}")
        if not path.is_file() or not path.stat().st_size:
            raise ValueError(f"invalid asset: {rel}")
        files[rel.as_posix()] = path
    return files


def validate(files):
    required = {"toon/clothes.ttx", "toon/eyes.ttx", "suit/departments.ttx", "suit/rental.ttx",
                "interiors/2605.ttm", "audio/1000.tsnd", "animprops/hq_periscope.tta"} | ANCHORS | TABLES
    required.update(f"zones/{zone}.{ext}" for zone in ZONES for ext in ("tz", "pts", "tmap"))
    missing = required.difference(files)
    if missing:
        raise ValueError(f"incomplete game data, missing {len(missing)} including {min(missing)}")
    groups = {name.split("/")[0] for name in files}
    if GROUPS - groups:
        raise ValueError(f"missing asset groups: {sorted(GROUPS - groups)}")
    rooms = [{p.stem for p in map(Path, files)
              if p.parent == Path("interiors") and p.suffix == ext and p.stem.isdecimal()}
             for ext in (".ttm", ".ttc", ".pts")]
    if len(rooms[0]) < 539 or not rooms[0] == rooms[1] == rooms[2]:
        raise ValueError("incomplete interior set")
    for zone in ZONES:
        with files[f"zones/{zone}.tz"].open("rb") as f:
            header = f.read(12)
            if len(header) != 12:
                raise ValueError(f"short zone header {zone}")
            magic, version, _, number = struct.unpack("<4sHHI", header)
            if zone == 2000 and version != 3:
                raise ValueError("expected current TTC scenery")
            if magic != b"TZ01" or number != zone or version not in (2, 3):
                raise ValueError(f"invalid zone {zone}")
    validate_golf(files)
    validate_club(files)


def validate_golf(files):
    """Every HoleInfo id needs its drawn hole and its GPH1 physics under the runtime names."""
    stale = sorted(n for n in files if n.startswith("golf/hole") and not n.startswith("golf/hole_"))
    if stale:
        raise ValueError(f"stale golf hole names, rebake with bake_golf.py: {stale[0]}")
    missing = [name.format(hole) for hole in GOLF_HOLES for name in GOLF_HOLE
               if name.format(hole) not in files] + sorted(GOLF_EQUIPMENT.difference(files))
    if missing:
        raise ValueError(f"incomplete golf data, missing {len(missing)} including {missing[0]}")
    for hole in GOLF_HOLES:
        data = files[GOLF_HOLE[1].format(hole)].read_bytes()
        if len(data) < GPH.size:
            raise ValueError(f"invalid golf physics {hole}")
        magic, version, _, tris = GPH.unpack_from(data)
        if (magic != b"GPH1" or version != 1 or not 0 < tris <= GPH_MAX_TRIANGLES
                or len(data) != GPH.size + GPH_TRIANGLE.size * tris):
            raise ValueError(f"invalid golf physics {hole}")
        surfaces = {t[9] for t in GPH_TRIANGLE.iter_unpack(data[GPH.size:])}
        if not surfaces <= GPH_SURFACES:
            raise ValueError(f"invalid golf surface {max(surfaces - GPH_SURFACES)} in hole {hole}")


def club_rooms(layout, floor):
    """The room names CountryClubLayout gives one floor of one layout."""
    return [CLUB_ROOM_NAMES[room] for room in CLUB_FLOOR_ROOMS[layout][floor]]


def ttc_variants(coll, name):
    """The maze variants of a TTC1 blob, after the checks CollisionWorld::adopt makes."""
    if len(coll) < TTC.size:
        raise ValueError(f"invalid floor collision {name}")
    (magic, version, _, _, _, cell, grid_w, grid_h, tris, caps, planes, triggers, *rest) = TTC.unpack_from(coll)
    tri_off, cap_off, plane_off, table_off, data_off, data_count, trig_off, size = rest[6:]

    def section(off, count, item):
        return off % 4 == 0 and off >= TTC.size and off + count * item <= len(coll)

    if (magic != b"TTC1" or version != 1 or size != len(coll) or not cell > 0 or not grid_w or not grid_h
            or tris > 65535 or caps > 65535 or not section(tri_off, tris, TTC_TRI)
            or not section(cap_off, caps, TTC_CAP) or not section(plane_off, planes, TTC_PLANE)
            or not section(table_off, grid_w * grid_h, 4) or not section(data_off, data_count, 2)
            or not section(trig_off, triggers, TTC_TRIGGER)):
        raise ValueError(f"invalid floor collision {name}")
    table = struct.unpack_from(f"<{grid_w * grid_h}I", coll, table_off)
    data = struct.unpack_from(f"<{data_count}H", coll, data_off)
    for off in table:
        counts = data[off:off + 6]
        if len(counts) != 6 or off + 6 + sum(counts) > data_count:
            raise ValueError(f"corrupt floor collision cells {name}")
        index = off + 6
        for k, count in enumerate(counts):
            limit = caps if k & 1 else tris
            if any(i >= limit for i in data[index:index + count]):
                raise ValueError(f"corrupt floor collision cells {name}")
            index += count
    for i in range(triggers):
        kind, _, count, first = struct.unpack_from("<BBHI", coll, trig_off + i * TTC_TRIGGER)
        if kind > 1 or first + count > (tris if kind else caps):
            raise ValueError(f"corrupt floor collision triggers {name}")
    return {coll[tri_off + TTC_TRI * i + 55] & 0x1F for i in range(tris)} - {0}


def tlf_rooms(name, data, key):
    """The room names and ids of one TLF1 floor and the maze variants in its collision."""
    if len(data) < TLF.size:
        raise ValueError(f"short floor {name}")
    (magic, version, kind, facility, layout, floor, pieces, doors, tris, pieces_off, doors_off, tris_off,
     coll_off, coll_size, size) = TLF.unpack_from(data)
    if (magic, version, kind, facility, layout, floor) != (b"TLF1", 1, 2, *key) or size != len(data):
        raise ValueError(f"invalid floor {name}")
    # bake_facility_floors.py writes pieces, door frames, floor triangles and collision in that
    # order, so no array may run into the next.
    if not (doors <= TLF_MAX_DOORS and TLF.size <= pieces_off and pieces_off + pieces * TLF_PIECE.size <= doors_off
            and doors_off + doors * TLF_DOOR.size <= tris_off
            and tris_off + tris * TLF_TRI.size <= coll_off and coll_off + coll_size <= size):
        raise ValueError(f"invalid floor {name}")
    rooms, ids = [], []
    for i in range(pieces):
        piece = TLF_PIECE.unpack_from(data, pieces_off + i * TLF_PIECE.size)
        if piece[2] != i % 2:  # Level::loadFloor: rooms and hallways alternate
            raise ValueError(f"invalid floor {name}")
        if not piece[2]:
            rooms.append(piece[0].split(b"\0")[0].decode("ascii", "replace"))
            ids.append(piece[4])
    if pieces != 2 * len(rooms) - 1:
        raise ValueError(f"invalid floor {name}")
    return rooms, ids, ttc_variants(data[coll_off:coll_off + coll_size], name)


def validate_club(files):
    """Every country club floor, its rooms, and each hedge maze room's descriptor, section and
    hedge models. The pinned layout says which floors have a maze room; such a floor must carry
    the maze's collision variants (bake_facility_floors.maze_collision), or it predates the
    maze bake."""
    mazes = {room: validate_maze(files, room) for room in MAZE_ROOMS}
    for facility, layouts in CLUB_LAYOUTS.items():
        for layout in layouts:
            for floor in range(CLUB_FLOORS[layout]):
                name = f"level/floors/club_{facility}_{layout}_{floor}.tlf"
                if name not in files:
                    raise ValueError(f"missing country club floor {name}")
                rooms, ids, variants = tlf_rooms(name, files[name].read_bytes(), (facility, layout, floor))
                expected = club_rooms(layout, floor)
                if rooms != expected:
                    raise ValueError(f"floor {name} has rooms {rooms}, the layout has {expected}")
                # Level::tryBeginFloor compares each piece's room id with the AI's level id.
                if tuple(ids) != CLUB_FLOOR_ROOMS[layout][floor]:
                    raise ValueError(f"floor {name} has room ids {ids}, the layout has "
                                     f"{list(CLUB_FLOOR_ROOMS[layout][floor])}")
                for room in rooms:
                    for ext in ("tz", "tlv"):
                        if f"level/{room}.{ext}" not in files:
                            raise ValueError(f"missing room level/{room}.{ext} for {name}")
                    if room in mazes:
                        sections, blocks = mazes[room]
                        need = {1 + 4 * i + r for i in range(sections) for r in range(4)}
                        need |= {17 + k for k in range(blocks)}
                        if not need <= variants:
                            raise ValueError(f"floor {name} lacks the {room} maze collision")


def validate_maze(files, room):
    """Every record LevelGames::loadMaze reads, with the exact section, hedge and hint
    counts and the distinct hedge names the room's model has."""
    name = f"level/{room}.tmz"
    if name not in files:
        raise ValueError(f"missing maze descriptor {name}")
    data = files[name].read_bytes()
    sections, blocks, hints = MAZE_ROOMS[room]
    size = (TMZ.size + TMZ_SECTION.size * sections + TMZ_BLOCK.size * len(blocks) + TMZ_POINTS.size
            + TMZ_HINT.size * hints)
    if len(data) != size or TMZ.unpack_from(data) != (b"TMZ1", 1, sections, len(blocks)):
        raise ValueError(f"invalid maze descriptor {name}")
    offset = TMZ.size + TMZ_SECTION.size * sections
    names = [TMZ_BLOCK.unpack_from(data, offset + i * TMZ_BLOCK.size)[0] for i in range(len(blocks))]
    if names != [block.encode().ljust(16, b"\0") for block in blocks]:
        raise ValueError(f"invalid maze blocks in {name}")
    offset += TMZ_BLOCK.size * len(blocks)
    points = TMZ_POINTS.unpack_from(data, offset)
    if points[6:] != (hints, 0) or points[:3] == points[3:6]:
        raise ValueError(f"invalid maze points in {name}")
    floats = [*TMZ_SECTION.iter_unpack(data[TMZ.size:TMZ.size + TMZ_SECTION.size * sections]),
              *(record[1:] for record in TMZ_BLOCK.iter_unpack(data[offset - TMZ_BLOCK.size * len(blocks):offset])),
              points[:6], *TMZ_HINT.iter_unpack(data[offset + TMZ_POINTS.size:])]
    if not all(math.isfinite(v) for record in floats for v in record):
        raise ValueError(f"non-finite maze value in {name}")
    need = [f"level/{room}_maze_{i}.ttm" for i in range(sections)]
    need += [f"level/{room}_hedge_{block}.ttm" for block in blocks]
    missing = [n for n in need if n not in files]
    if missing:
        raise ValueError(f"incomplete maze {room}, missing {missing[0]}")
    return sections, len(blocks)


def stage(data, baked, dest):
    files = assets(data)
    validate(files)
    boot = assets(baked, boot=True)
    if BOOT.difference(boot):
        raise ValueError("incomplete boot assets")
    # Place always reads this boot path, including when the zone streams from data.
    boot["ttc_sz.pts"] = files["zones/2000.pts"]
    dest.mkdir()
    for group, entries in (("baked", boot), ("data", files)):
        for name, path in entries.items():
            target = dest / group / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, target)
    (dest / "full-game").write_text("1\n")
    print(f"RomFS: {len(files)} game files, {len(boot)} boot files, full-game marker")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path)
    parser.add_argument("dest", type=Path)
    args = parser.parse_args()
    stage(args.data, Path(__file__).resolve().parents[2] / "romfs/baked", args.dest)
