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


def ttc(variants):
    """A TTC1 blob whose triangles carry the given maze variants (flags bits 24-28)."""
    tris = [0] + sorted(variants)
    head = bytearray(96)
    head[:4] = b"TTC1"
    struct.pack_into("<I", head, 24, len(tris))
    struct.pack_into("<I", head, 64, 96)
    return bytes(head) + b"".join(bytes(52) + struct.pack("<I", v << 24) for v in tris)


def maze_variants(sections, blocks):
    return {1 + 4 * i + r for i in range(sections) for r in range(4)} | {17 + k for k in range(blocks)}


def tlf(key, rooms, variants):
    """A TLF1 club floor: rooms joined by hallways, with its collision."""
    pieces = []
    for i, room in enumerate(rooms):
        if i:
            pieces.append(game.TLF_PIECE.pack(b"connector_tunnel_a", 2 * i - 1, 1, 0, -1, 0, *[0.0] * 18))
        pieces.append(game.TLF_PIECE.pack(room.encode(), 2 * i, 0, 0, i, 0, *[0.0] * 18))
    coll = ttc(variants)
    coll_off = game.TLF.size + len(pieces) * game.TLF_PIECE.size
    size = coll_off + len(coll)
    head = game.TLF.pack(b"TLF1", 1, 2, *key, len(pieces), 0, 0, game.TLF.size, coll_off, coll_off,
                         coll_off, len(coll), size)
    return head + b"".join(pieces) + coll


def tmz(sections, blocks):
    data = game.TMZ.pack(b"TMZ1", 1, sections, len(blocks)) + bytes(48 * sections)
    for block in blocks:
        data += block.encode().ljust(16, b"\0") + bytes(48)
    return data + bytes(28)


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
        mazes = sorted(game.MAZE_ROOMS)
        entrance = "BossbotCountryClubEntrance_Action00"
        for room in (entrance, *mazes):
            for ext in ("tz", "tlv"):
                write(self.data / f"level/{room}.{ext}")
        for room, (sections, blocks) in game.MAZE_ROOMS.items():
            names = game.MAZE_BLOCKS[:blocks]
            write(self.data / f"level/{room}.tmz", tmz(sections, names))
            for i in range(sections):
                write(self.data / f"level/{room}_maze_{i}.ttm")
            for block in names:
                write(self.data / f"level/{room}_hedge_{block}.ttm")
        n = 0
        for facility, layouts in game.CLUB_LAYOUTS.items():
            for layout in layouts:
                for floor in range(game.CLUB_FLOORS[layout]):
                    key = (facility, layout, floor)
                    rooms, variants = [entrance], set()
                    if n % 6:  # every sixth floor has no maze room, like the real layouts
                        maze = mazes[n % 3]
                        rooms.append(maze)
                        variants = maze_variants(*game.MAZE_ROOMS[maze])
                    write(self.data / "level/floors/club_{}_{}_{}.tlf".format(*key), tlf(key, rooms, variants))
                    n += 1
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
                  (golf / "hole_5.gph", gph(game.GPH_MAX_TRIANGLES + 1)),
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
        write(golf / "hole_3.gph", gph(game.GPH_MAX_TRIANGLES))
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
                  (level / f"{room2}.tmz", tmz(3, game.MAZE_BLOCKS)),
                  (level / f"{room2}.tmz", tmz(4, game.MAZE_BLOCKS[:3])),
                  (level / f"{room2}.tmz", tmz(4, ("HedgeBlock_9_9", *game.MAZE_BLOCKS[1:]))),
                  (level / f"{room0}.tmz", b"TMZ1"),
                  (level / "floors/club_10500_0_0.tlf", None),
                  (level / "floors/club_10700_8_8.tlf", None),
                  (level / "floors/club_10600_3_1.tlf", b"TLF1"),
                  # A floor baked before the maze split has no maze collision variants.
                  (level / "floors/club_10500_0_1.tlf",
                   tlf((10500, 0, 1), ["BossbotCountryClubEntrance_Action00", room1], set())),
                  (level / "floors/club_10500_0_1.tlf",
                   tlf((10500, 0, 2), ["BossbotCountryClubEntrance_Action00", room1], maze_variants(2, 0)))]
        for path, replacement in cases:
            with self.subTest(path=path.name, replacement=replacement and replacement[:8]):
                self.expect_reject(path, replacement)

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
