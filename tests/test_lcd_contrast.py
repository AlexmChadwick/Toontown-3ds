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


if __name__ == "__main__":
    unittest.main()
