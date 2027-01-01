"""Check small bottom LCD labels against the fills used by the draw calls."""
from pathlib import Path
import re
import unittest


UI = Path(__file__).resolve().parents[1] / "source/ui"
THEME = (UI / "theme.h").read_text()


def rgb(args):
    return tuple(int(component, 0) for component in args.split(","))


COLORS = {name: rgb(value) for name, value in
          re.findall(r"constexpr u32 (k\w+) = rgb\(([^)]+)\)", THEME)}


def luminance(color):
    channels = [component / 255 for component in color]
    return sum(weight * (c / 12.92 if c <= .04045 else ((c + .055) / 1.055) ** 2.4)
               for weight, c in zip((.2126, .7152, .0722), channels))


class LcdContrast(unittest.TestCase):
    def check_pair(self, ink, fill):
        lo, hi = sorted(map(luminance, (COLORS[ink], fill)))
        self.assertGreaterEqual((hi + .05) / (lo + .05), 4.5, (ink, fill))

    def test_battle(self):
        panel = (UI / "battle_panel.cpp").read_text()
        for label in ("Fire", "Lured"):
            with self.subTest(label=label):
                fill, ink = re.search(
                    r'roundRect\(rx[^;]+theme::(k\w+), [^;]+;\s*'
                    r'text\(rx[^;]+?\b(k\w+), "' + label + r'"\)', panel).groups()
                self.check_pair(ink, COLORS[fill])
        fill = re.search(r'v.rewardSent \? theme::kGrey : theme::(k\w+)', panel)[1]
        ink = re.search(r'\b(k\w+), pad::battle::kContinueW - 8, "Continue"', panel)[1]
        self.check_pair(ink, COLORS[fill])
        # The inactive Cog name sits on the kGrey card; active sits on kPaper.
        # The name must not use kInkSoft and kInk must clear 4.5:1 on both cards.
        name_call = re.search(r'textFit\(name, rx, kCogY \+ 1[^;]+;', panel).group()
        self.assertNotIn("kInkSoft", name_call, "Cog name must not use kInkSoft")
        card = re.search(r'c\.active \? theme::(k\w+) : theme::(k\w+)', panel).groups()
        for fill_name in card:
            with self.subTest(cog_card=fill_name):
                self.check_pair("kInk", COLORS[fill_name])

    def test_shops(self):
        tracks = re.search(r"kTrackColors\[7\] = \{([^}]+)", THEME)[1]
        colors = [rgb(args) for args in re.findall(r"rgb\(([^)]+)\)", tracks)]
        self.assertEqual(len(colors), 7)
        theme = (UI / "theme.cpp").read_text()
        locked, sound = map(float, re.findall(r"mix\(color, kPaper, ([.0-9]+)f\)", theme))
        blue = int(re.search(r"track == (\d+) \? mix", theme)[1])
        for file in ("shop_panel.cpp", "minigame_purchase_panel.cpp"):
            panel = (UI / file).read_text()
            self.assertIn("theme::shopTrackFill(t, profile_.trackAccess[t])", panel)
            ink = re.search(r"DrawText\(&trackText_[^;]+theme::(k\w+)\);", panel)[1]
            error = re.search(r"note_\[0\] \? theme::(k\w+) :", panel)[1]
            self.check_pair(error, COLORS["kPaper"])
            for i, color in enumerate(colors):
                for mix in (locked, sound if i == blue else 0):
                    with self.subTest(shop=file, track=i, paper=mix):
                        fill = tuple(int(c + (p - c) * mix + .5)
                                     for c, p in zip(color, COLORS["kPaper"]))
                        self.check_pair(ink, fill)

    def test_cell_text(self):
        # Every gag cell draws its have/max count or locked dash in one ink. The cell
        # text must use kInk (not kInkSoft) and that ink must clear 4.5:1 against all
        # four cell faces: locked mix, bought yellow, buyable mix, paper shade.
        shop = (UI / "shop_panel.cpp").read_text()
        cell_locked = float(re.search(r"kTrackColors\[t\], theme::kPaper, ([.0-9]+)f", shop)[1])
        cell_buyable = float(re.search(r"kTrackColors\[t\], theme::kWhite, ([.0-9]+)f", shop)[1])
        tracks = re.search(r"kTrackColors\[7\] = \{([^}]+)", THEME)[1]
        track_colors = [rgb(args) for args in re.findall(r"rgb\(([^)]+)\)", tracks)]
        for file in ("shop_panel.cpp", "minigame_purchase_panel.cpp"):
            panel = (UI / file).read_text()
            call = re.search(r"DrawText\(&cellText_[^;]+;", panel).group()
            self.assertNotIn("kInkSoft", call, f"{file} cell text must not use kInkSoft")
            faces = [("paper_shade", COLORS["kPaperShade"]), ("yellow", COLORS["kYellow"])]
            for i, color in enumerate(track_colors):
                faces.append((f"locked_{i}", tuple(
                    int(c + (p - c) * cell_locked + .5)
                    for c, p in zip(color, COLORS["kPaper"]))))
                faces.append((f"buyable_{i}", tuple(
                    int(c + (w - c) * cell_buyable + .5)
                    for c, w in zip(color, COLORS["kWhite"]))))
            for name, fill in faces:
                with self.subTest(shop=file, face=name):
                    self.check_pair("kInk", fill)

    def test_cancel_button(self):
        # The Cancel label is white on the red purchase button gradient. Check the ink
        # against every gradient stop (top, mid, bottom) extracted from theme.cpp.
        theme = (UI / "theme.cpp").read_text()
        stops = re.search(r"kRedBtn = \{[^}]*rgb\(([^)]+)\), rgb\(([^)]+)\), rgb\(([^)]+)\),\s*"
                          r"rgb\(([^)]+)\)\}", theme).groups()
        outline, top, mid, bottom = (rgb(s) for s in stops)
        for file in ("shop_panel.cpp", "minigame_purchase_panel.cpp"):
            panel = (UI / file).read_text()
            ink = re.search(r"textCentered\(btnText_\[3\][^;]+?theme::(k\w+),", panel)[1]
            for name, fill in (("top", top), ("mid", mid), ("bottom", bottom)):
                with self.subTest(shop=file, stop=name):
                    self.check_pair(ink, fill)


if __name__ == "__main__":
    unittest.main()
