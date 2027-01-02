"""Host regression tests for TT_ATLAS_WORLD_DETAIL. Set TT_DETAIL_ZONES to also check a full bake."""
import hashlib
import os
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import near_detail
import street_atlas as atlas
import tz


class Source:
    def __init__(self, name, side=128):
        self.name = name
        self.image = np.full((side, side, 4), 255, np.uint8)
        self.image[::2, 1::2, :3] = 0

    def getName(self):
        return self.name


class Detail(unittest.TestCase):
    def test_native_coverage_and_alpha(self):
        sources = [Source("local_palette_3cmla_1")]
        cache = atlas._SourceCache(sources)
        lo, hi = np.array([0.01, 0.01]), np.array([0.49, 0.49])
        img = np.full((64, 64, 4), 255, np.uint8)
        placed = {0: (0, 0)}
        with patch.dict(near_detail.ACCEPTED, {1: {0: [0]}}):
            tiles = {0: (lo, hi, 64, 64, img)}
            near_detail.upgrade(1, 0, sources, cache, tiles, placed, 128, 128, False)
            np.testing.assert_array_equal(tiles[0][4], sources[0].image[64:, :64])
            self.assertTrue(np.all(tiles[0][0] <= lo) and np.all(tiles[0][1] >= hi))
            sources[0].image[64, 0, 3] = 0
            with self.assertRaises(ValueError):
                near_detail.upgrade(1, 0, sources, cache, tiles, placed, 128, 128, False)

    def test_sign_stays_on_its_page(self):
        sources = [Source("sign_test"), Source("other")]
        tiles = {i: (np.zeros(2), np.ones(2), 64, 64, s.image[:64, :64]) for i, s in enumerate(sources)}
        placed = {0: (0, 0), 1: (176, 0)}
        with patch.dict(near_detail.ACCEPTED, {1: {0: [0]}}):
            mask, prev = near_detail.upgrade(1, 0, sources, atlas._SourceCache(sources),
                                             tiles, placed, 256, 128, True)
        self.assertEqual(tiles[0][2:4], (112, 112))
        self.assertLessEqual(placed[0][0] + 128, placed[1][0])
        self.assertEqual(placed[1], (176, 0))
        # Simulate a replacement page with different RGB and alpha in every block.
        class Page:
            data = bytes(len(prev))
        self.assertTrue(mask.any() and not mask.all())
        near_detail.protect_neighbors(Page, (mask, prev), True)
        new = np.frombuffer(Page.data, '<u8').reshape(-1, 2)
        self.assertFalse(new[:, 0].any() or new[~mask, 1].any())
        np.testing.assert_array_equal(new[mask, 1], np.frombuffer(prev, '<u8').reshape(-1, 2)[mask, 1])

    @unittest.skipUnless(os.environ.get('TT_DETAIL_ZONES'), 'requires the full resources bake')
    def test_verified_bake(self):
        root = Path(os.environ['TT_DETAIL_ZONES'])
        # Linux bakes of 2027-01-01 (docs/test-log.md). Bake twice, compare with the old
        # zones and look at renders before changing one.
        expected = {
            1000: '044c3e73def0cf895518c774151bc21ef0cef6e81c45bea995d11eeb75fb37d9',
            1100: '109fbe99748f80c79458b7e195ee82276944c8506f8de9b36762e309f643ac2f',
            1200: '21d5d65ce9de2f575fb006169d6ac8fce219e72739d7e1dfea0d05622ca712be',
            1300: 'befd3738668dcaf39bf779101e1ad37757f353016250b868f7c4422a62b364e2',
            20000: '13a737e578614c738b637eb6be0ca1a9d8507fb123a1ec2f2ad09aee75d038ca',
            2100: 'adc8d9c4d58b4ad0bfb8036246f325096259577dcf4d9c04fca9aa261280efdb',
            2200: '5da66e86be3e7ebd218a90c55fb1cdafff2d982fdc518d8152f7b4e53461fda5',
            2300: 'd12c6a92f45738b07908a88124dc277434cfcedde7dffbaa946caac8f3ca9725',
            3000: 'aa279aa176effc28e48c3c9a16a4b2495c3a0f937d7c96fb8a80a3efeede1ffa',
            3100: '9346cdde3929fcb12fa55cf2534a4755de81247f7cf96ed2a7d71c4fc936eb3b',
            3200: '2d32fa44caa075ac5fda8472ad14097fc7778c26c4e9bd23b684e9f26bf959aa',
            3300: '2725705128462e66915351e0126d23d48ef4a0587aea4fbdd2ebb172c2b1f719',
            4000: '86c3e89015af1fbf3ed5f512c9a4d5e1b1e6fddd0cada05099e3e37b5dc4ce7f',
            4100: 'e601140bca885336b279705140d1874653729bcfdfcda15178cd868c2ee75cc8',
            4200: '758d917cae24bf8442a99cbe9af99e2a4150989e7328ee333664c0f10464a79a',
            4300: '6de2d980adec3c58e84d2e666f5d22ef70b54d44f03c63b2ae5900906c0be01e',
            5000: '4c4b3a580825979551e5d1476248cee8c191a79595d54d23541b7006dc19ed0f',
            5100: 'a6365c112e1b5bb245703cb6fc6a7f1adb70e3a402bb335c864fae280547a861',
            5200: '4636a6824f21419a9a564c68ca930f6c852132bef58c589a5c359df67635373c',
            5300: '33953aae2c2bf49257453a62075173c6d8539c8493a7b52ef4bf43491600f7f7',
            9000: '37bbf395310729cdab03df44975fe6dccb828b3e3e97dfed3ece53c22f5d982d',
            9100: '2041c3d67e464981ec3f0781afb92fecb174325f8d246a11c0934301030b83a6',
            9200: 'a8586f0e328b3de926e4fc7e7920095f0c00a84475fe7fcb697fd7a93e465b18',
        }
        self.assertEqual(expected.keys(), near_detail.ACCEPTED.keys())
        for zone, sha in expected.items():
            with self.subTest(zone=zone):
                data = (root / f'{zone}.tz').read_bytes()
                self.assertEqual(tz.validate(data)['branch'], zone)
                self.assertEqual(hashlib.sha256(data).hexdigest(), sha)


if __name__ == '__main__':
    unittest.main()
