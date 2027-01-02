"""Host checks for the optional TTC near-atlas bake, without the original art."""
import sys
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import street_atlas as atlas
import ttm


class Source:
    WM_repeat = 1
    this = 0

    def __init__(self, name, side=128):
        self.name = name
        self.image = np.full((side, side, 4), 255, np.uint8)
        self.image[:, ::2, :2] = 0

    def getName(self):
        return self.name

    def getWrapU(self):
        return 0

    getWrapV = getWrapU


class DetailTest(unittest.TestCase):
    def test_same_page_and_geometry_with_three_times_the_sign_texels(self):
        sources = [Source(n) for n in sorted(atlas._TTC_SIGNS)]
        sources[0].image[0, :, 3] = 0
        vs = np.array([[0, 0, 0, 0, 0, 1, 1, 1, 1], [4, 0, 0, 1, 0, 1, 1, 1, 1],
                       [0, 0, 3, 0, 1, 1, 1, 1, 1]], dtype=np.float64)
        batch = ttm.Batch(0, ttm.BLEND_ALPHA_TEST, False, 0, 0, vs, np.arange(3))

        def bake(enabled):
            pages, batches, stats = atlas.build_local(sources, [[batch]], mip_levels=4, ttc_detail=enabled)
            self.assertEqual((len(pages[0]), len(batches[0])), (1, 1))
            page = pages[0][0]
            self.assertEqual((page.w, page.h, page.fmt, page.mips), (128, 128, ttm.GPU_ETC1A4, 4))
            b = batches[0][0]
            np.testing.assert_array_equal(b.verts[:, :3], vs[:, :3])
            np.testing.assert_array_equal(b.indices, batch.indices)
            self.assertEqual(b.blend, batch.blend)
            size = stats[0]['sizes'][0][1:]
            np.testing.assert_array_equal(np.ptp(b.verts[:, 3:5], axis=0) * 128, size)
            return size, len(page.data)

        before, old_bytes = bake(False)
        after, new_bytes = bake(True)
        self.assertEqual((before, after), ((64, 48), (96, 96)))
        self.assertEqual(old_bytes, new_bytes)

    def test_sign_grows_without_overlapping_its_neighbour(self):
        sources = [Source('sign_donaldSdock'), Source('other')]
        neighbour = np.full((48, 48, 4), 80, np.uint8)
        tiles = {0: (np.zeros(2), np.ones(2), 48, 48, None),
                 1: (np.zeros(2), np.ones(2), 48, 48, neighbour)}
        placed = {0: (0, 0), 1: (64, 0)}
        out = atlas._ttc_detail_page(sources, atlas._SourceCache(sources), tiles, placed, 256, 128, 8)
        self.assertEqual(set(out), set(placed))
        self.assertEqual(tiles[0][2:4], (96, 96))
        self.assertIs(tiles[1][-1], neighbour)
        occupied = np.zeros((128, 256), bool)
        for i, (x, y) in out.items():
            w, h = tiles[i][2:4]
            block = occupied[y:y + h + 16, x:x + w + 16]
            self.assertEqual(block.shape, (h + 16, w + 16))
            self.assertFalse(block.any())
            block[:] = True

    def test_tight_page_keeps_original_placements_and_tiles(self):
        sources = [Source('sign_donaldSdock'), Source('other')]
        tiles = {i: (np.zeros(2), np.ones(2), 48, 48, None) for i in range(2)}
        placed = {0: (0, 0), 1: (64, 0)}
        result = atlas._ttc_detail_page(sources, atlas._SourceCache(sources), tiles, placed, 128, 128, 8)
        self.assertEqual(result, placed)
        self.assertEqual([tile[2:4] for tile in tiles.values()], [(48, 48)] * 2)

    def test_hq_frame_is_source_aligned_without_cropping_the_margin(self):
        source = Source('toontown_central_tutorial_palette_3cmla_2', 256)
        lo, hi = np.array([2.49, 14.0]) / 256, np.array([126.15, 253.7]) / 256
        tiles = {0: (lo, hi, 128, 240, None)}
        page = {0: (0, 0)}
        atlas._ttc_detail_page([source], atlas._SourceCache([source]), tiles, page, 256, 256, 8)
        low, high, w, h, crop = tiles[0]
        self.assertTrue(np.all(low <= lo) and np.all(high >= hi))
        np.testing.assert_array_equal((high - low) * 256, [w, h])
        np.testing.assert_array_equal(crop, source.image[2:242, :128])
        # A neighbouring transparent swatch must never enter the opaque page.
        source.image[2, 0, 3] = 0
        tiles[0] = (lo, hi, 128, 240, None)
        atlas._ttc_detail_page([source], atlas._SourceCache([source]), tiles, page, 256, 256, 8)
        self.assertIsNone(tiles[0][-1])


if __name__ == '__main__':
    unittest.main()
