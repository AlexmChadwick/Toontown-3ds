"""Zone and collision bytes must not go through BLAS or LAPACK, or follow the CPU's sort."""
import ast
from pathlib import Path
import sys
import unittest

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import portable

# Everything bake_street.py and bake_coghq.py run between the sources and a zone file.
MODULES = ('bake_street', 'bake_coghq', 'street_atlas', 'street_lod', 'ground_split', 'collide', 'assemble',
           'dna', 'extract', 'sign_text', 'ttm', 'tz', 'etc1', 'hq_arrivals', 'runtime_props',
           'bake_moving_props', 'bake_collision', 'bake_zone', 'bake_model', 'anim_props', 'portable')
# np.matmul stays allowed: etc1 multiplies small whole numbers, which every kernel sums exactly.
BLAS = {'dot', 'vdot', 'inner', 'tensordot', 'inv', 'solve', 'det', 'lstsq', 'svd', 'eig', 'eigh', 'pinv', 'qr'}


def unsafe(source):
    """Line numbers of calls whose result can depend on the CPU."""
    found = []
    for node in ast.walk(ast.parse(source)):
        if isinstance(node, ast.BinOp) and isinstance(node.op, ast.MatMult):
            found.append((node.lineno, '@'))
        if not isinstance(node, ast.Call) or not isinstance(node.func, ast.Attribute):
            continue
        owner, name = ast.unparse(node.func.value), node.func.attr
        words = {k.arg: k.value for k in node.keywords}
        if owner in ('np', 'np.linalg') and name in BLAS:
            found.append((node.lineno, name))
        if owner == 'np.linalg' and name == 'norm' and 'axis' not in words:
            found.append((node.lineno, 'norm without axis'))
        if owner == 'np' and name == 'argsort' and ast.unparse(words.get('kind', ast.Constant(None))) != "'stable'":
            found.append((node.lineno, 'unstable argsort'))
        if owner == 'np' and name in ('argpartition', 'partition') and 'longdouble' not in ast.unparse(node):
            found.append((node.lineno, 'vector partition'))
    return found


class Portable(unittest.TestCase):
    def test_zone_bake_uses_no_cpu_dependent_call(self):
        for name in MODULES:
            with self.subTest(name):
                self.assertEqual(unsafe((HERE / (name + '.py')).read_text()), [])

    def test_the_scan_sees_each_kind(self):
        for line in ('a @ b', 'np.dot(a, b)', 'np.linalg.inv(a)', 'np.linalg.norm(a)', 'np.argsort(a)',
                     'np.argpartition(a, 3)'):
            self.assertEqual(len(unsafe(line)), 1, line)
        self.assertEqual(unsafe("np.linalg.norm(a, axis=1); np.argsort(a, kind='stable')"), [])

    def test_same_values_as_numpy(self):
        rng = np.random.default_rng(3)
        for tri in rng.uniform(-50, 50, (200, 3, 9)):
            e = np.stack((tri[1, :3] - tri[0, :3], tri[2, :3] - tri[0, :3]), axis=1)
            d = np.stack((tri[1, 3:5] - tri[0, 3:5], tri[2, 3:5] - tri[0, 3:5]), axis=1)
            np.testing.assert_allclose(portable.world_per_uv(tri), np.linalg.norm(e @ np.linalg.inv(d), axis=0),
                                       rtol=1e-9)
            np.testing.assert_allclose(portable.length(tri[0]), np.linalg.norm(tri[0]), rtol=1e-12)
            np.testing.assert_allclose(portable.solve2(*d.ravel(), 2.0, 3.0), np.linalg.solve(d, [2.0, 3.0]),
                                       rtol=1e-9)
        self.assertIsNone(portable.world_per_uv(np.zeros((3, 9))))


if __name__ == '__main__':
    unittest.main()
