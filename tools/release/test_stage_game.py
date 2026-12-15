"""Run with python3 -B tools/release/test_stage_game.py. No game data needed."""
import ast
from pathlib import Path
import re
import shutil
import struct
import tempfile
import unittest

if __package__:
    from . import stage_game as game
else:
    import stage_game as game


ROOT = Path(__file__).resolve().parents[2]


def write(path, content=b"x"):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(content)


def gph(tris=2, surface=0):
    record = struct.pack("<9fB3x", *[0.0] * 9, surface)
    return struct.pack("<4sHHI", b"GPH1", 1, 0, tris) + record * tris


def ttc(variants, version=1):
    """A TTC1 blob whose triangles carry the given maze variants (flags bits 24-28), in a
    one-cell grid that lists every triangle, laid out as collide.py writes it."""
    tris = [0] + sorted(variants)
    tri_off = game.TTC.size
    table_off = tri_off + game.TTC_TRI * len(tris)
    data_off = table_off + 4
    cell = [len(tris), 0, 0, 0, 0, 0, *range(len(tris))]
    trig_off = data_off + (2 * len(cell) + 3) // 4 * 4
    size = trig_off + game.TTC_TRIGGER
    head = game.TTC.pack(b"TTC1", version, 0, 0.0, 0.0, 8.0, 1, 1, len(tris), 0, 0, 1, *[0.0] * 6,
                         tri_off, table_off, table_off, table_off, data_off, len(cell), trig_off, size)
    body = b"".join(bytes(52) + struct.pack("<I", v << 24) for v in tris)
    body += struct.pack("<I", 0) + struct.pack(f"<{len(cell)}H", *cell).ljust(trig_off - data_off, b"\0")
    return head + body + struct.pack("<BBHI", 1, 0, 1, 0).ljust(game.TTC_TRIGGER, b"\0")


def maze_variants(sections, blocks):
    return {1 + 4 * i + r for i in range(sections) for r in range(4)} | {17 + k for k in range(blocks)}


def floor_variants(rooms):
    variants = set()
    for room in rooms:
        if room in game.MAZE_ROOMS:
            sections, blocks, _ = game.MAZE_ROOMS[room]
            variants |= maze_variants(sections, len(blocks))
    return variants


ROOM_IDS = {name: room for room, name in game.CLUB_ROOM_NAMES.items()}
# bake_facility_floors.py DOOR and FLOOR_TRI widths, pinned here so the fixture does not
# follow a change to the validator's structs.
DOOR_SIZE, TRI_SIZE = 52, 40
DOOR_RECORD = struct.pack("<HH12f", 0, 0, *[0.0] * 12)
TRI_RECORD = struct.pack("<HH9f", 0, 0, *[0.0] * 9)


def tlf(key, rooms, variants=None, coll=None, trailing_hallway=False, doors=1, tris=2, ids=None):
    """A TLF1 club floor as bake_facility_floors.py lays it out: rooms joined by hallways,
    door frames, floor triangles, then its collision on a 16-byte boundary. Each room piece
    carries its CountryClubRoomSpecs id unless ids says otherwise."""
    ids = [ROOM_IDS[room] for room in rooms] if ids is None else ids
    pieces = []
    for i, room in enumerate(rooms):
        if i:
            pieces.append(game.TLF_PIECE.pack(b"connector_tunnel_a", 2 * i - 1, 1, 0, -1, 0, *[0.0] * 18))
        pieces.append(game.TLF_PIECE.pack(room.encode(), 2 * i, 0, 0, ids[i], 0, *[0.0] * 18))
    if trailing_hallway:
        pieces.append(game.TLF_PIECE.pack(b"connector_tunnel_a", len(pieces), 1, 0, -1, 0, *[0.0] * 18))
    if coll is None:
        coll = ttc(floor_variants(rooms) if variants is None else variants)
    doors_off = game.TLF.size + len(pieces) * game.TLF_PIECE.size
    tris_off = doors_off + doors * DOOR_SIZE
    records = b"".join(pieces) + DOOR_RECORD * doors + TRI_RECORD * tris
    coll_off = (game.TLF.size + len(records) + 15) & ~15
    size = coll_off + len(coll)
    head = game.TLF.pack(b"TLF1", 1, 2, *key, len(pieces), doors, tris, game.TLF.size, doors_off, tris_off,
                         coll_off, len(coll), size)
    return head + records.ljust(coll_off - game.TLF.size, b"\0") + coll


def tmz(room, sections=None, blocks=None, hints=None, pad=0, finish=(1.0, 2.0, 0.0), hint=(3.0, 4.0, 0.0)):
    """A maze descriptor for room as bake_level.maze_parts writes it; the arguments
    override the room's real section count, hedge names and hint count."""
    real = game.MAZE_ROOMS[room]
    sections = real[0] if sections is None else sections
    blocks = real[1] if blocks is None else blocks
    hints = real[2] if hints is None else hints
    data = game.TMZ.pack(b"TMZ1", 1, sections, len(blocks)) + game.TMZ_SECTION.pack(*[1.0] * 12) * sections
    for block in blocks:
        data += game.TMZ_BLOCK.pack(block.encode(), *[1.0] * 12)
    return data + game.TMZ_POINTS.pack(0.0, 0.0, 0.0, *finish, hints, pad) + game.TMZ_HINT.pack(*hint) * hints


def club_floor(name):
    """The (key, path) of a floor file name like club_10500_0_0."""
    key = tuple(int(n) for n in name.split("_")[1:])
    return key, f"floors/{name}.tlf"


def upstream():
    for ref in (ROOT / "ref" / "open-toontown", ROOT / "ref" / "ref" / "open-toontown"):
        if (ref / "toontown").is_dir():
            return ref
    return None


def assigned(path, name):
    """The value of the module's last top-level assignment to name, with plain name
    references to other assignments resolved."""
    values = {}
    for node in ast.parse(path.read_text()).body:
        if isinstance(node, ast.Assign) and isinstance(node.targets[0], ast.Name):
            values[node.targets[0].id] = node.value
    value = values[name]
    while isinstance(value, ast.Name) and value.id in values:
        value = values[value.id]
    return value, values


class StageGame(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        self.data, self.boot, self.dest = root / "data", root / "baked", root / "romfs"
        for name in (*game.BOOT, "ttc_sz.pts"):
            write(self.boot / name, b"original")
        for name in ("toon/clothes.ttx", "toon/eyes.ttx", "suit/departments.ttx",
                     "suit/rental.ttx", "audio/1000.tsnd", "animprops/hq_periscope.tta",
                     *game.ANCHORS, *game.TABLES):
            write(self.data / name)
        for zone in game.ZONES:
            base = self.data / "zones" / str(zone)
            version = 3 if zone == 2000 else 2
            write(base.with_suffix(".tz"), struct.pack("<4sII", b"TZ01", version, zone))
            write(base.with_suffix(".pts"), b"current")
            write(base.with_suffix(".tmap"))
        for room in range(2605, 2605 + 539):
            for ext in ("ttm", "ttc", "pts"):
                write(self.data / f"interiors/{room}.{ext}")
        for hole in game.GOLF_HOLES:
            write(self.data / f"golf/hole_{hole}.ttm")
            write(self.data / f"golf/hole_{hole}.gph", gph())
        for name in game.GOLF_EQUIPMENT:
            write(self.data / name)
        for room in game.CLUB_ROOM_NAMES.values():
            for ext in ("tz", "tlv"):
                write(self.data / f"level/{room}.{ext}")
        for room, (sections, blocks, _) in game.MAZE_ROOMS.items():
            write(self.data / f"level/{room}.tmz", tmz(room))
            for i in range(sections):
                write(self.data / f"level/{room}_maze_{i}.ttm")
            for block in blocks:
                write(self.data / f"level/{room}_hedge_{block}.ttm")
        for facility, layouts in game.CLUB_LAYOUTS.items():
            for layout in layouts:
                for floor in range(game.CLUB_FLOORS[layout]):
                    key = (facility, layout, floor)
                    write(self.data / "level/floors/club_{}_{}_{}.tlf".format(*key),
                          tlf(key, game.club_rooms(layout, floor)))
        for group in game.GROUPS:
            if not (self.data / group).exists():
                write(self.data / group / "sample.ttm")

    def stage(self):
        game.stage(self.data, self.boot, self.dest)

    def test_full_package(self):
        ignored = ("toon/index.json", "zones/before/2000.tz", "zones/2000.paths")
        for name in ignored:
            write(self.data / name)
        self.stage()
        self.assertEqual((self.dest / "full-game").read_text(), "1\n")
        self.assertEqual((self.dest / "baked/ttc_sz.pts").read_bytes(), b"current")
        self.assertEqual((self.dest / "data/zones/2000.pts").read_bytes(), b"current")
        self.assertEqual((self.boot / "ttc_sz.pts").read_bytes(), b"original")
        for name in ignored:
            self.assertFalse((self.dest / "data" / name).exists())

    def test_reject_incomplete_or_invalid(self):
        for path, replacement in ((self.data / "zones/2200.tmap", None),
                                  (self.data / "interiors/2606.ttm", None),
                                  (self.boot / "ttc_sz.ttm", None),
                                  (self.data / "interiors/2606.ttc", None),
                                  (self.data / "zones/2300.tz", b"TZ01"),
                                  (self.data / "zones/2000.tz", struct.pack("<4sII", b"TZ01", 2, 2000)),
                                  (self.data / "toon/eyes.ttx", b""),
                                  (self.data / "zones/2000.tz", struct.pack("<4sII", b"TZ01", 3, 2300))):
            with self.subTest(path=path):
                original = path.read_bytes()
                if replacement is None:
                    path.unlink()
                else:
                    path.write_bytes(replacement)
                with self.assertRaises(ValueError):
                    self.stage()
                self.assertFalse(self.dest.exists())
                path.write_bytes(original)

    def test_package_golf_and_maze(self):
        self.stage()
        room = "BossbotCountryClubMazeRoom_Battle02"
        for name in ("golf/hole_0.ttm", "golf/hole_35.gph", f"level/{room}.tmz",
                     f"level/{room}_maze_3.ttm", f"level/{room}_hedge_HedgeBlock_2_3.ttm",
                     "level/floors/club_10700_8_8.tlf"):
            self.assertTrue((self.dest / "data" / name).is_file(), name)

    def expect_reject(self, path, replacement=None):
        original = path.read_bytes() if path.exists() else None
        if replacement is None:
            path.unlink()
        else:
            write(path, replacement)
        try:
            with self.assertRaises(ValueError):
                self.stage()
            self.assertFalse(self.dest.exists())
        finally:
            shutil.rmtree(self.dest, ignore_errors=True)
            if original is None:
                path.unlink()
            else:
                path.write_bytes(original)

    def test_reject_incomplete_golf(self):
        golf = self.data / "golf"
        cases = [(golf / f"hole_{hole}.{ext}", None) for hole in (0, 17, 18, 35) for ext in ("ttm", "gph")]
        cases += [(golf / "golf_cart3.ttm", None),
                  (golf / "hole_5.gph", b"GPH1"),
                  (golf / "hole_5.gph", gph()[:-1]),
                  (golf / "hole_5.gph", gph(0)),
                  (golf / "hole_5.gph", b"GPH2" + gph()[4:]),
                  # Physics::load refuses both: over 20,000 triangles, or an unknown surface.
                  (golf / "hole_5.gph", gph(20001)),
                  (golf / "hole_0.gph", gph(1, 255)),
                  (golf / "hole_0.gph", gph(2)[:48] + b"\x01" + gph(2)[49:]),
                  # The old 18-model bake used terrain names the runtime never asks for.
                  (golf / "hole1.ttm", b"x"),
                  (golf / "hole18.gph", gph())]
        for path, replacement in cases:
            with self.subTest(path=path.name, replacement=replacement and replacement[:16], size=replacement and len(replacement)):
                self.expect_reject(path, replacement)

    def test_accept_golf_limits(self):
        golf = self.data / "golf"
        write(golf / "hole_3.gph", gph(20000))  # golf_logic.cpp Physics::load's limit
        write(golf / "hole_4.gph", b"".join([gph(4)[:12]] + [gph(1, s)[12:] for s in (0, 2, 3, 4)]))
        self.stage()

    def test_reject_incomplete_maze(self):
        level = self.data / "level"
        room0, room1, room2 = sorted(game.MAZE_ROOMS)
        cases = [(level / f"{room}.tmz", None) for room in game.MAZE_ROOMS]
        cases += [(level / f"{room0}_maze_0.ttm", None),
                  (level / f"{room1}_maze_1.ttm", None),
                  (level / f"{room2}_maze_3.ttm", None),
                  (level / f"{room2}_hedge_HedgeBlock_0_1.ttm", None),
                  (level / f"{room2}_hedge_HedgeBlock_2_3.ttm", None),
                  (level / f"{room2}.tz", None),
                  (level / f"{room1}.tlv", None),
                  (level / "BossbotCountryClubGreenRoom_Action02.tz", None),
                  (level / f"{room2}.tmz", tmz(room2, sections=3)),
                  (level / f"{room2}.tmz", tmz(room2, blocks=game.MAZE_BLOCKS[:3])),
                  (level / f"{room2}.tmz", tmz(room2, blocks=("HedgeBlock_9_9", *game.MAZE_BLOCKS[1:]))),
                  (level / f"{room0}.tmz", b"TMZ1")]
        for path, replacement in cases:
            with self.subTest(path=path.name, replacement=replacement and replacement[:8]):
                self.expect_reject(path, replacement)

    def test_reject_malformed_maze_descriptor(self):
        level = self.data / "level"
        room0, room1, room2 = sorted(game.MAZE_ROOMS)
        full = tmz(room2)
        points = game.TMZ.size + 4 * game.TMZ_SECTION.size + 4 * game.TMZ_BLOCK.size
        cases = [(room0, tmz(room0)[:8]), (room1, tmz(room1)[:8]),
                 # Cut before the entrance and finish, the short read loadMaze gives up on.
                 (room2, full[:points]), (room2, full[:-1]), (room2, full + b"\0"),
                 (room0, b"TMZ2" + tmz(room0)[4:]), (room0, tmz(room0)[:4] + b"\2" + tmz(room0)[5:]),
                 (room0, tmz(room0)[:-game.TMZ_HINT.size]),
                 (room0, tmz(room0, hints=6)), (room0, tmz(room0, hints=8)),
                 (room1, tmz(room1, pad=1)), (room1, tmz(room1, finish=(0.0, 0.0, 0.0))),
                 (room1, tmz(room1, hint=(float("nan"), 0.0, 0.0))),
                 (room2, full[:points] + game.TMZ_POINTS.pack(0.0, 0.0, float("inf"), 1.0, 1.0, 1.0, 28, 0)
                  + full[points + game.TMZ_POINTS.size:]),
                 (room2, tmz(room2, blocks=(*game.MAZE_BLOCKS[1:], game.MAZE_BLOCKS[0]))),
                 (room2, full.replace(b"HedgeBlock_0_1\0\0", b"HedgeBlock_0_1\0x"))]
        for room, replacement in cases:
            with self.subTest(room=room, size=len(replacement)):
                self.expect_reject(level / f"{room}.tmz", replacement)

    def test_reject_hint_count(self):
        """A 168-byte Battle00 descriptor with all seven hints but a count of 8 at byte 80."""
        room = "BossbotCountryClubMazeRoom_Battle00"
        data = bytearray(tmz(room))
        self.assertEqual((len(data), struct.unpack_from("<H", data, 80)), (168, (7,)))
        struct.pack_into("<H", data, 80, 8)
        self.expect_reject(self.data / "level" / f"{room}.tmz", bytes(data))

    def test_reject_duplicate_hedge(self):
        """HedgeBlock_0_2 written over HedgeBlock_0_1 must not hide the missing 0_1 model."""
        level = self.data / "level"
        room = "BossbotCountryClubMazeRoom_Battle02"
        blocks = ("HedgeBlock_0_2", *game.MAZE_BLOCKS[1:])
        (level / f"{room}_hedge_HedgeBlock_0_1.ttm").unlink()
        self.expect_reject(level / f"{room}.tmz", tmz(room, blocks=blocks))
        write(level / f"{room}_hedge_HedgeBlock_0_1.ttm")
        self.expect_reject(level / f"{room}.tmz", tmz(room, blocks=blocks))

    def test_reject_floor_against_layout(self):
        level = self.data / "level"
        entrance = "BossbotCountryClubEntrance_Action00"
        cases = []
        for name in ("club_10500_0_0", "club_10700_8_8"):
            key, path = club_floor(name)
            cases.append((level / path, None))
        key, path = club_floor("club_10500_0_0")
        rooms = game.club_rooms(0, 0)
        self.assertEqual(rooms[2], "BossbotCountryClubMazeRoom_Battle00")
        self.assertEqual(game.CLUB_FLOOR_ROOMS[0][0], (0, 2, 5, 9, 17))
        # Battle00's room id is the int16 at byte 612 of its piece (the third room, fifth piece).
        renumbered = bytearray(tlf(key, rooms))
        self.assertEqual(game.TLF.size + 4 * game.TLF_PIECE.size + 52, 612)
        self.assertEqual(struct.unpack_from("<h", renumbered, 612), (5,))
        struct.pack_into("<h", renumbered, 612, 0)
        swapped = [*rooms[:2], entrance, *rooms[3:]]
        # A floor that drops its maze room for another room and clears every maze variant.
        cases += [(level / path, tlf(key, swapped, set())),
                  (level / path, tlf(key, swapped)),
                  # The right rooms without the maze collision: baked before the maze split.
                  (level / path, tlf(key, rooms, set())),
                  (level / path, tlf(key, rooms, maze_variants(1, 0) - {4})),
                  (level / path, tlf(key, rooms[:-1])),
                  (level / path, tlf(key, rooms, trailing_hallway=True)),
                  (level / path, tlf((10500, 0, 1), rooms)),
                  # Battle00 keeps its name but carries another room id.
                  (level / path, bytes(renumbered)),
                  (level / path, tlf(key, rooms, ids=[0, 2, 4, 9, 17])),
                  (level / path, b"TLF1")]
        # The rooms in layout order, but a room piece where Level::loadFloor expects a hallway.
        whole, size = tlf(key, rooms), game.TLF_PIECE.size
        first = game.TLF.size + size
        cases.append((level / path, whole[:first] + whole[first + size:first + 2 * size]
                      + whole[first:first + size] + whole[first + 2 * size:]))
        # A floor the layout gives no maze must still have its own rooms.
        key, path = club_floor("club_10600_3_0")
        self.assertFalse(set(game.club_rooms(3, 0)) & set(game.MAZE_ROOMS))
        cases.append((level / path, tlf(key, game.club_rooms(3, 1))))
        for path, replacement in cases:
            with self.subTest(path=path.name, replacement=replacement and replacement[:8]):
                self.expect_reject(path, replacement)

    def test_reject_floor_collision(self):
        key, path = club_floor("club_10600_4_2")
        path = self.data / "level" / path
        rooms = game.club_rooms(4, 2)
        good = ttc(floor_variants(rooms))

        def patched(offset, fmt, value):
            data = bytearray(good)
            struct.pack_into(fmt, data, offset, value)
            return bytes(data)

        header = game.TTC.unpack_from(good)
        tri_off, data_off, data_count, trig_off = header[18], header[22], header[23], header[24]
        cases = {"version 2": ttc(floor_variants(rooms), version=2),
                 "magic": b"TTC0" + good[4:],
                 "short": good[:game.TTC.size - 1],
                 "file size": patched(92, "<I", len(good) + 4),
                 "truncated": good[:-4],
                 "cell size": patched(16, "<f", 0.0),
                 "grid": patched(20, "<H", 0),
                 "triangle section": patched(64, "<I", len(good)),
                 "unaligned": patched(64, "<I", tri_off + 2),
                 "too many triangles": patched(24, "<I", 70000),
                 "cell data count": patched(84, "<I", data_count + 1000),
                 "cell offset": patched(game.TTC.size + game.TTC_TRI * header[8], "<I", data_count),
                 "cell index": patched(data_off + 12, "<H", header[8]),
                 "trigger kind": patched(trig_off, "<B", 2),
                 "trigger range": patched(trig_off + 4, "<I", header[8])}
        for label, coll in cases.items():
            with self.subTest(case=label):
                self.expect_reject(path, tlf(key, rooms, coll=coll))
        whole = tlf(key, rooms)
        self.expect_reject(path, whole[:-1])
        bad = bytearray(whole)
        struct.pack_into("<I", bad, game.TLF.size - 8, len(good) + 1)  # coll_size past the end
        self.expect_reject(path, bytes(bad))

    def test_reject_floor_records(self):
        """Door frames (52 bytes) and floor triangles (40 bytes) stay inside their sections."""
        key, path = club_floor("club_10500_0_0")
        path = self.data / "level" / path
        rooms = game.club_rooms(0, 0)
        whole = tlf(key, rooms)
        head = game.TLF.unpack_from(whole)
        pieces_end = head[9] + head[6] * game.TLF_PIECE.size
        self.assertEqual((head[7], head[8], head[10]), (1, 2, pieces_end))
        self.assertEqual((len(DOOR_RECORD), len(TRI_RECORD)), (DOOR_SIZE, TRI_SIZE))
        self.assertEqual((game.TLF_DOOR.size, game.TLF_TRI.size), (52, 40))
        # Doors at 1,200, triangles at 1,252, collision at 1,344.
        self.assertEqual((head[10], head[11], head[12]), (1200, 1252, 1344))

        def patched(offset, value, fmt="<I"):
            data = bytearray(whole)
            struct.pack_into(fmt, data, offset, value)
            return bytes(data)

        cases = {"door offset at end": patched(28, len(whole)),
                 "door offset into collision": patched(28, head[12]),
                 "door offset inside pieces": patched(28, pieces_end - DOOR_SIZE),
                 "door offset one byte into pieces": patched(28, 1199),
                 "triangle offset one byte into doors": patched(32, 1251),
                 "triangles one byte into collision": patched(32, 1265),
                 "door count past triangles": patched(18, 2, "<H"),
                 "door count past end": patched(18, 3000, "<H"),
                 "triangle offset at end": patched(32, len(whole)),
                 "triangle offset into collision": patched(32, head[12] - TRI_SIZE),
                 "triangle offset before doors": patched(32, head[10]),
                 "triangle count into collision": patched(20, (head[12] - head[11]) // TRI_SIZE + 1),
                 "triangle count past end": patched(20, 3529),
                 "piece offset into doors": patched(24, game.TLF.size + 4)}
        for label, replacement in cases.items():
            with self.subTest(case=label):
                self.expect_reject(path, replacement)

    def test_accept_floor_records(self):
        key, path = club_floor("club_10500_0_0")
        write(self.data / "level" / path, tlf(key, game.club_rooms(0, 0), doors=0, tris=0))
        key, path = club_floor("club_10500_0_1")
        write(self.data / "level" / path, tlf(key, game.club_rooms(0, 1), doors=3, tris=5))
        key, path = club_floor("club_10500_0_2")
        write(self.data / "level" / path, tlf(key, game.club_rooms(0, 2), doors=32, tris=5))
        self.stage()

    def test_reject_pieces_inside_header(self):
        """tlf_rooms refuses pieces at 47 even when the shifted pieces and every later
        section still read as a valid floor."""
        key = club_floor("club_10500_0_0")[0]
        whole = tlf(key, game.club_rooms(0, 0))
        data = bytearray(whole)
        data[47:1199] = whole[48:1200]
        data[:48] = whole[:48]
        struct.pack_into("<I", data, 24, 47)
        with self.assertRaises(ValueError):
            game.tlf_rooms("shifted", bytes(data), key)

    def test_accept_floor_triangles_exact_fit(self):
        """Two triangles at 1,264 end exactly where the collision starts at 1,344."""
        key, path = club_floor("club_10500_0_0")
        data = bytearray(tlf(key, game.club_rooms(0, 0)))
        self.assertEqual(game.TLF.unpack_from(data)[12], 1344)
        struct.pack_into("<I", data, 32, 1264)
        write(self.data / "level" / path, bytes(data))
        self.stage()

    def test_reject_floor_doors_over_client_limit(self):
        """level.h keeps 32 door frames; a complete 33-door floor would lose one."""
        self.assertIn("kMaxDoorFrames = 32;", (ROOT / "source/world/level.h").read_text())
        key, path = club_floor("club_10500_0_0")
        self.expect_reject(self.data / "level" / path, tlf(key, game.club_rooms(0, 0), doors=33, tris=5))

    def test_runtime_and_bake_names_agree(self):
        golf = (ROOT / "source/world/golf.cpp").read_text()
        maze = (ROOT / "source/world/level_games.cpp").read_text()
        for pattern in game.GOLF_HOLE:
            ext = pattern.rsplit(".", 1)[1]
            self.assertIn(f"data/{pattern.replace('{}', '%d')}", golf)
            baker = "bake_golf.py" if ext == "ttm" else "bake_golf_physics.py"
            self.assertIn(f'"hole_%d.{ext}"', (ROOT / "tools/pipeline" / baker).read_text())
        for pattern in ("data/level/%s.tmz", "data/level/%s_maze_%d.ttm", "data/level/%s_hedge_%s.ttm"):
            self.assertIn(pattern, maze)
        bake_level = (ROOT / "tools/pipeline/bake_level.py").read_text()
        for pattern in ("f'{level}.tmz'", "f'{level}_maze_{i}.ttm'", "f'{level}_hedge_{block}.ttm'"):
            self.assertIn(pattern, bake_level)
        self.assertIn(repr(game.MAZE_BLOCKS), bake_level)

    @unittest.skipIf(upstream() is None, "ref/open-toontown not checked out")
    def test_tables_match_upstream(self):
        ref = upstream() / "toontown"
        holes = ast.literal_eval(assigned(ref / "golf/GolfGlobals.py", "HoleInfo")[0])
        self.assertEqual(sorted(holes), list(game.GOLF_HOLES))
        table = assigned(ref / "coghq/CountryClubManagerAI.py", "CountryClubId2Layouts")[0]
        globals_src = (ref / "toonbase/ToontownGlobals.py").read_text()
        ids = {key.attr: int(re.search(rf"^{key.attr} = (\d+)", globals_src, re.M).group(1)) for key in table.keys}
        layouts = {ids[k.attr]: ast.literal_eval(v) for k, v in zip(table.keys, table.values)}
        self.assertEqual(layouts, game.CLUB_LAYOUTS)
        # The module ends with countryClubLayouts = testLayout, which the AI and client use.
        floors, names = assigned(ref / "coghq/CountryClubLayout.py", "countryClubLayouts")
        self.assertEqual(tuple(len(names[layout.id].elts) for layout in floors.elts), game.CLUB_FLOORS)
        mazes = {p.stem for p in (ref / "coghq").glob("BossbotCountryClub*.py")
                 if "'type': 'maze'" in p.read_text()}
        self.assertEqual(mazes, set(game.MAZE_ROOMS))
        room_names = ast.literal_eval(assigned(ref / "coghq/CountryClubRoomSpecs.py",
                                               "BossbotCountryClubRoomId2RoomName")[0])
        self.assertEqual(room_names, game.CLUB_ROOM_NAMES)
        rooms = tuple(tuple(ast.literal_eval(names[layout.id])) for layout in floors.elts)
        self.assertEqual(rooms, tuple(tuple(map(tuple, f)) for f in game.CLUB_FLOOR_ROOMS))
        # QA-20261119-613: Battle00, 01 and 02 are on 21, 15 and 9 floors; 9 floors have none.
        uses = [next((r for r in game.club_rooms(layout, floor) if r in game.MAZE_ROOMS), None)
                for layout in range(9) for floor in range(game.CLUB_FLOORS[layout])]
        self.assertEqual([uses.count(r) for r in (*sorted(game.MAZE_ROOMS), None)], [21, 15, 9, 9])

    def test_reject_non_game_data(self):
        for name in ("data/zones/2000.tz", "toon/other.bin", "audio/data/other.ttm",
                     "server.txt", "audio/server.txt", "audio/dspfirm.cdc"):
            with self.subTest(name=name):
                path = self.data / name
                write(path)
                with self.assertRaises(ValueError):
                    self.stage()
                self.assertFalse(self.dest.exists())
                path.unlink()

    def test_reject_symlink(self):
        (self.data / "toon/extra.ttm").symlink_to(self.boot / "ttc_sz.ttm")
        with self.assertRaises(ValueError):
            self.stage()
        self.assertFalse(self.dest.exists())

    def test_preserve_existing_destination(self):
        marker = self.dest / "full-game"
        write(marker, b"keep")
        with self.assertRaises(FileExistsError):
            self.stage()
        self.assertEqual(list(self.dest.iterdir()), [marker])
        self.assertEqual(marker.read_bytes(), b"keep")


if __name__ == "__main__":
    unittest.main()
