"""TTC plane distances must not depend on the BLAS kernel NumPy picks."""
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import patch

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import collide

# A wall of the tutorial street. The products nearly cancel, so a fused multiply-add
# leaves a tiny negative distance where separate rounding gives zero.
WALL = ((-4.37113897078234e-07, 10.0, -1.9999998807907104), (-4.37113897078234e-07, 10.0, 19.999998092651367),
        (0.0, 0.0, 19.999998092651367))


def blas(*args, **kwargs):
    raise AssertionError('BLAS result in a collision file')


class Portable(unittest.TestCase):
    def test_triangles_and_cells_avoid_blas(self):
        mesh = collide.CollisionMesh()
        with patch.object(np, 'dot', blas), patch.object(np.linalg, 'norm', blas):
            self.assertTrue(mesh.add_tri(*WALL, collide.WALL, np.array([1.0, 0.0, 0.0])))
            data, _ = mesh.pack()
        distance = struct.unpack_from('<13f', data, collide.HEADER_SIZE)[12]
        self.assertEqual(distance, 0.0)


if __name__ == '__main__':
    unittest.main()
