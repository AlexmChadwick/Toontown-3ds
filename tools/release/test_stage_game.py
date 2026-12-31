"""Run with python3 -B tools/release/test_stage_game.py. No game data needed."""
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import unittest

if __package__:
    from . import build_full_3dsx as homebrew
    from . import stage_game as game
else:
    import build_full_3dsx as homebrew
    import stage_game as game


def write(path, content=b"x"):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(content)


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
                     "golf/golf_cart3.ttm", "golf/putter.ttm", *game.ANCHORS, *game.TABLES):
            write(self.data / name)
        for hole in range(36):
            write(self.data / f"golf/hole_{hole}.ttm", b"TTM1" + bytes(64))
            write(self.data / f"golf/hole_{hole}.gph", struct.pack("<4sHHI", b"GPH1", 1, 0, 1) + bytes(40))
        for zone in game.ZONES:
            base = self.data / "zones" / str(zone)
            version = 3 if zone == 2000 else 2
            write(base.with_suffix(".tz"), struct.pack("<4sII", b"TZ01", version, zone))
            write(base.with_suffix(".pts"), b"current")
            write(base.with_suffix(".tmap"))
        for street in (1100, 1200, 1300, 2100, 2200, 2300, 3100, 3200, 3300, 4100, 4200,
                       4300, 5100, 5200, 5300, 9100, 9200):
            for ext in ("tsp", "tsb"):
                write(self.data / f"zones/{street}.{ext}")
        write(self.data / "cogbldg/cogbldg.tcb")
        for floor in range(3):
            for ext in ("ttm", "ttc"):
                write(self.data / f"cogbldg/floor_{floor}.{ext}")
        for room in (*range(2605, 2605 + 537), 20501, 20502):
            for ext in ("ttm", "ttc", "pts"):
                write(self.data / f"interiors/{room}.{ext}",
                      struct.pack("<4sH", b"TTM1", 1) if ext == "ttm" else b"x")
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
                                  (self.data / "golf/hole_0.ttm", None),
                                  (self.data / "golf/hole_34.ttm", b"wrong"),
                                  (self.data / "golf/hole_35.gph", None),
                                  (self.data / "golf/hole_1.gph", b"GPH1"),
                                  (self.data / "golf/hole_2.gph", struct.pack("<4sHHI", b"GPH1", 1, 0, 2) + bytes(40)),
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

    @unittest.skipUnless(shutil.which("rsync"), "SD packaging requires rsync")
    def test_sd_package_defaults(self):
        package = Path(__file__).resolve().parents[1] / "dev/make_sd_package.sh"
        app = self.data.parent / "test.3dsx"
        write(app)
        command = ["bash", str(package), "--src", str(self.data), "--3dsx", str(app),
                   "--out", str(self.dest)]
        subprocess.run(command, check=True, stdout=subprocess.DEVNULL)
        server = self.dest / "3ds/toontown3ds/server.txt"
        self.assertNotRegex(server.read_text(), r"(?m)^\s*(host|port|token)\s*=")
        custom = "host=127.0.0.1\nport=7100\ntoken=existing\n"
        server.write_text(custom)
        subprocess.run(command, check=True, stdout=subprocess.DEVNULL)
        self.assertEqual(server.read_text(), custom)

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

    def test_critical_cog_files(self):
        files = game.assets(self.data)
        for name in ("zones/2100.tsp", "zones/9200.tsb", "cogbldg/cogbldg.tcb",
                     "cogbldg/floor_0.ttm", "cogbldg/floor_2.ttc"):
            with self.subTest(name=name):
                incomplete = files.copy()
                del incomplete[name]
                with self.assertRaisesRegex(ValueError, name):
                    game.validate(incomplete)

    def test_pooled_tutorial_room(self):
        rooms = self.data / "interiors"
        write(rooms / "20502.ttm", struct.pack("<4sH", b"TTM1", 2))
        pool = rooms / "textures.ttp"
        header = struct.pack("<4sHHII4I", b"TTP1", 1, 0, 1, 256, 0, 0, 0, 0)
        for content in (None, b"bad", header):
            with self.subTest(content=content):
                if content:
                    write(pool, content)
                with self.assertRaisesRegex(ValueError, "textures.ttp"):
                    self.stage()
                self.assertFalse(self.dest.exists())
        write(pool, header + bytes(224))
        self.stage()
        self.assertEqual((self.dest / "data/interiors/textures.ttp").read_bytes(), pool.read_bytes())

    def test_tutorial_rooms_cannot_be_replaced_by_unrelated_rooms(self):
        rooms = self.data / "interiors"
        for ext in ("ttm", "ttc", "pts"):
            (rooms / f"20501.{ext}").rename(rooms / f"3200.{ext}")
        with self.assertRaisesRegex(ValueError, "20501"):
            self.stage()
        self.assertFalse(self.dest.exists())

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

    def test_full_3dsx_preserves_existing_files(self):
        output = self.data.parent / "existing.3dsx"
        write(output, b"keep")
        with self.assertRaisesRegex(ValueError, "already exists"):
            homebrew.build(self.data, output)
        self.assertEqual(output.read_bytes(), b"keep")
        with self.assertRaisesRegex(ValueError, "outside"):
            homebrew.build(self.data, self.data / "bad.3dsx")

    @unittest.skipUnless(shutil.which("3dsxtool") and all(
        (homebrew.ROOT / f"toontown3ds.{ext}").is_file() for ext in ("elf", "smdh", "3dsx")),
                         "requires make and 3dsxtool")
    def test_full_3dsx_round_trip(self):
        output = self.data.parent / "full.3dsx"
        developer = homebrew.ROOT / "toontown3ds.3dsx"
        homebrew.build(self.data, output)
        game.stage(self.data, homebrew.ROOT / "romfs/baked", self.dest)
        homebrew.verify(output, developer, self.dest)
        marker = self.dest / "full-game"
        marker.write_bytes(b"0\n")
        with self.assertRaisesRegex(ValueError, "byte mismatch"):
            homebrew.verify(output, developer, self.dest)
        marker.write_bytes(b"1\n")
        with output.open("r+b") as f:
            f.seek(homebrew.HEADER.size)
            byte = f.read(1)[0]
            f.seek(homebrew.HEADER.size)
            f.write(bytes([byte ^ 1]))
        with self.assertRaisesRegex(ValueError, "executable"):
            homebrew.verify(output, developer, self.dest)


if __name__ == "__main__":
    unittest.main()
