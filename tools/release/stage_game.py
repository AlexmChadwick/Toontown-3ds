"""Stage the complete game in a fresh RomFS without touching developer files."""
import argparse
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
# CountryClubManagerAI.CountryClubId2Layouts and the floor count of each
# CountryClubLayout.countryClubLayouts entry: the 54 floors the AI can create.
CLUB_LAYOUTS = {10500: (0, 1, 2), 10600: (3, 4, 5), 10700: (6, 7, 8)}
CLUB_FLOORS = (3, 3, 3, 6, 6, 6, 9, 9, 9)
# The country club rooms with a DistributedMaze entity, with the sections and removable
# hedge blocks bake_level.maze_parts writes for each (level_games.cpp loadMaze).
MAZE_ROOMS = {"BossbotCountryClubMazeRoom_Battle00": (1, 0),
              "BossbotCountryClubMazeRoom_Battle01": (2, 0),
              "BossbotCountryClubMazeRoom_Battle02": (4, 4)}
TLF = struct.Struct("<4sHHIHHHHIIIIIII")
TLF_PIECE = struct.Struct("<48sHBBhH12f3f3f")
TMZ = struct.Struct("<4sHBB")
MAZE_BLOCKS = ("HedgeBlock_0_1", "HedgeBlock_0_2", "HedgeBlock_1_3", "HedgeBlock_2_3")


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


def tlf_rooms(name, data, key):
    """The room names of one TLF1 floor and the maze variants in its collision."""
    if len(data) < TLF.size:
        raise ValueError(f"short floor {name}")
    (magic, version, kind, facility, layout, floor, pieces, _, _, pieces_off, _, _,
     coll_off, coll_size, size) = TLF.unpack_from(data)
    if (magic, version, kind, facility, layout, floor) != (b"TLF1", 1, 2, *key) or size != len(data):
        raise ValueError(f"invalid floor {name}")
    rooms = []
    for i in range(pieces):
        piece = TLF_PIECE.unpack_from(data, pieces_off + i * TLF_PIECE.size)
        if not piece[2]:
            rooms.append(piece[0].split(b"\0")[0].decode())
    coll = data[coll_off:coll_off + coll_size]
    if coll[:4] != b"TTC1" or len(coll) < 96:
        raise ValueError(f"invalid floor collision {name}")
    (tris,), (tri_off,) = struct.unpack_from("<I", coll, 24), struct.unpack_from("<I", coll, 64)
    variants = {coll[tri_off + 56 * i + 55] & 0x1F for i in range(tris)} - {0}
    return rooms, variants


def validate_club(files):
    """Every country club floor, its rooms, and each hedge maze room's descriptor, section and
    hedge models. A floor with a maze room must carry the maze's collision variants
    (bake_facility_floors.maze_collision), or it predates the maze bake."""
    for facility, layouts in CLUB_LAYOUTS.items():
        for layout in layouts:
            for floor in range(CLUB_FLOORS[layout]):
                name = f"level/floors/club_{facility}_{layout}_{floor}.tlf"
                if name not in files:
                    raise ValueError(f"missing country club floor {name}")
                rooms, variants = tlf_rooms(name, files[name].read_bytes(), (facility, layout, floor))
                for room in rooms:
                    for ext in ("tz", "tlv"):
                        if f"level/{room}.{ext}" not in files:
                            raise ValueError(f"missing room level/{room}.{ext} for {name}")
                    if room not in MAZE_ROOMS:
                        continue
                    sections, blocks = validate_maze(files, room)
                    need = {1 + 4 * i + r for i in range(sections) for r in range(4)}
                    need |= {17 + k for k in blocks}
                    if not need <= variants:
                        raise ValueError(f"floor {name} lacks the {room} maze collision")


def validate_maze(files, room):
    name = f"level/{room}.tmz"
    if name not in files:
        raise ValueError(f"missing maze descriptor {name}")
    data = files[name].read_bytes()
    if len(data) < TMZ.size:
        raise ValueError(f"invalid maze descriptor {name}")
    magic, version, sections, blocks = TMZ.unpack_from(data)
    if (magic, version, sections, blocks) != (b"TMZ1", 1, *MAZE_ROOMS[room]):
        raise ValueError(f"invalid maze descriptor {name}")
    need = [f"level/{room}_maze_{i}.ttm" for i in range(sections)]
    offset = TMZ.size + 48 * sections
    block_ids = []
    for _ in range(blocks):
        block = data[offset:offset + 16].split(b"\0")[0].decode()
        if block not in MAZE_BLOCKS:
            raise ValueError(f"invalid maze block {block} in {name}")
        block_ids.append(MAZE_BLOCKS.index(block))
        need.append(f"level/{room}_hedge_{block}.ttm")
        offset += 64
    missing = [n for n in need if n not in files]
    if missing:
        raise ValueError(f"incomplete maze {room}, missing {missing[0]}")
    return sections, block_ids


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
