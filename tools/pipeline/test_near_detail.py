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
        expected = {
            1000: 'ac749ba16269533127eb7cf033a419168e11693385158d31fb72f5b030b42e13',
            1100: '0df14e10a4ae2d3939e1a06f6d348628267b2731b213f0bbeb4542689ada75e8',
            1200: '62abc23e23e859ace12ed3887aabc8b38f45371390f16559e12d1113895a1585',
            1300: '255d7faadbb391f1f45d561e83f981fd761c436ecb0f41c8cdee67b712dd77dc',
            20000: '29fb9271bceafd8f71bff90452ccea5761de07f63bd53654654b71710a1d93db',
            2100: 'c16ad8d7b6ec31ec4359e616eb30a21d22bd8354a9a5b43a226e700c4b83d483',
            2200: 'd533af8d863889cee9a0438334b727e88e4bee3b58776eca2a66fd8e7cb386f0',
            2300: 'e8d3e9c67c8b35c5fed3e577b9c52b8c8ee95ff6d8a60aa1050a0ed81c44b673',
            3000: 'b619edf87983a4bc0561b272ffd998da7bf5c4a80995df63ebfa1cee50b0677e',
            3100: 'de494b246628268db33f27cb4fe6b04b2801114ca80bbb5a31953a2aea2fd3d8',
            3200: 'd963990d5326ec3d30337a01cd0582b60c5d09efcbfb3bdd26d4c32b1d2a46d7',
            3300: '12349807d637d2e401e6ffb1a8762d9cee6d59b87aaa7ef296a799162b8b36f8',
            4000: '311266960020c5c4cf723c2ae300feed00496a406a657ef4b8bee5a87c085d22',
            4100: '5937bb21835361cae1843dcf46ef459de30e1d08ec54632a1a59b24b78d0ef8f',
            4200: 'a44c874322ff8ade1e360e7817b3485862ac86c9537a6da48c423d9a34762762',
            4300: '1c9db119008946560604b6e13a92cbc2efd790c8392d10f967df914ce88bd61d',
            5000: '5adc09b3c6e87b9631924625dad47ed066e7981a9f9f5b91b31d513678512d0c',
            5100: '6b844642fc8aca92cf6d8b685b6d7df3b0fb5229909b808b1596b158698d6d5c',
            5200: '898ebeec5cbdb9548ef0081661c1ce98cf96d8878936c5229ce34494c660651a',
            5300: '62c8937370ef56e0364085659b0902b6dd48935135734103a5dfb174981f5b74',
            9000: '52c539c1596e6c90f90897a4409198925b9a19be789994b090289587b0f814d9',
            9100: 'eae13e16dfd50c7fe798a574e67bb092851614b744241cdfc554f275b1ffbc21',
            9200: '52ac5c9173c2f034761fb358b579541c72c89fa2abd38385e1e331a883a19cf4',
        }
        self.assertEqual(expected.keys(), near_detail.ACCEPTED.keys())
        for zone, sha in expected.items():
            with self.subTest(zone=zone):
                data = (root / f'{zone}.tz').read_bytes()
                self.assertEqual(tz.validate(data)['branch'], zone)
                self.assertEqual(hashlib.sha256(data).hexdigest(), sha)


if __name__ == '__main__':
    unittest.main()
