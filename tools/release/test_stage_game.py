"""Run with python3 -B tools/release/test_stage_game.py. No game data needed."""
from pathlib import Path
import struct
import tempfile
import unittest

if __package__:
    from . import stage_game as game
else:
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
        for room in range(2605, 2605 + 539):
            for ext in ("ttm", "ttc", "pts"):
                write(self.data / f"interiors/{room}.{ext}")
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
