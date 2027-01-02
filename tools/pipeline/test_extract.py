"""Shrunk textures: Panda's Gaussian where it is sound, never its read past the weight table."""
from pathlib import Path
import sys
import unittest

import numpy as np
from panda3d.core import PNMImage, Texture

sys.path.insert(0, str(Path(__file__).resolve().parent))
import extract


def picture(w, h, channels, seed=1):
    img = PNMImage(w, h, channels, 255)
    values = np.random.default_rng(seed).integers(0, 256, (h, w, 4)).tolist()
    for y in range(h):
        for x in range(w):
            r, g, b, a = values[y][x]
            if channels >= 3:
                img.setXelVal(x, y, r, g, b)
            else:
                img.setXelVal(x, y, r)
            if channels in (2, 4):
                img.setAlphaVal(x, y, a)
    return img


def values(img):
    return np.array([[(*img.getXelVal(x, y), img.getAlphaVal(x, y) if img.hasAlpha() else 255)
                      for x in range(img.getXSize())] for y in range(img.getYSize())])


class Shrink(unittest.TestCase):
    def test_matches_panda_where_its_table_is_long_enough(self):
        # Reductions above 1.2, or none, on each axis.
        for w, h, to_w, to_h in ((128, 128, 64, 64), (100, 64, 64, 64), (64, 90, 32, 64), (256, 32, 64, 8)):
            for channels in (1, 2, 3, 4):
                with self.subTest(size=(w, h), channels=channels):
                    img = picture(w, h, channels)
                    stock = PNMImage(to_w, to_h, channels, 255)
                    stock.gaussianFilterFrom(1.0, img)
                    off = np.abs(values(extract._shrink(img, to_w, to_h)) - values(stock))
                    self.assertLessEqual(int(off.max()), 1)      # float against double rounding
                    self.assertLess(float((off > 0).mean()), 0.002)

    def test_small_reduction_uses_the_gaussian_tail(self):
        # From 152 to 128 the kernel reaches weight 3; Panda allocates only 0 to 2.
        f = 152 / 128
        tails = 0
        for i in range(128):
            centre = (i + 0.5) * f - 0.5
            far = int(np.floor(centre - 1.5 * f))
            if far < 0 or int(centre - far + 0.5) != 3:
                continue
            tails += 1
            row = np.zeros((152, 1))
            row[far] = 1.0
            reach = range(far, int(np.ceil(centre + 1.5 * f)) + 1)
            weights = [np.exp(-2 * (int(abs(k - centre) + 0.5) / f) ** 2) for k in reach if k < 152]
            self.assertAlmostEqual(extract._gauss_axis(row, 128)[i, 0], weights[0] / sum(weights), places=6)
        self.assertGreater(tails, 10)

    def test_texture_pixels_never_calls_the_panda_filter(self):
        tex = Texture('crop')
        tex.load(picture(152, 63, 4))
        self.assertNotIn('.gaussianFilterFrom(', Path(extract.__file__).read_text())
        first = extract.texture_pixels(tex, 256)[0]
        self.assertEqual(first.shape, (32, 128, 4))
        np.testing.assert_array_equal(first, extract.texture_pixels(tex, 256)[0])


if __name__ == '__main__':
    unittest.main()
