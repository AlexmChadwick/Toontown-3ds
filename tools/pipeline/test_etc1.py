"""ETC1 output must not depend on the CPU that runs the bake."""
import os
from pathlib import Path
import subprocess
import sys
import unittest

HERE = Path(__file__).resolve().parent
# Close colours leave many equal errors among the candidates.
ENCODE = """
import hashlib, sys
sys.path.insert(0, sys.argv[1])
import numpy as np
import etc1
rng = np.random.default_rng(1)
blocks = rng.integers(0, 256, (2048, 1, 3)) + rng.integers(-20, 21, (2048, 16, 3))
words = etc1.encode_blocks(np.clip(blocks, 0, 255).astype(np.uint8), 2)
print(hashlib.sha256(words.astype('<u8').tobytes()).hexdigest())
"""
EXPECTED = '6fce7544cdbb184f2c47b175c75100deb60b5afa10ecb21fc18b2dbcd7d08fec'
DISPATCH = """
from numpy._core._multiarray_umath import __cpu_dispatch__, __cpu_features__
print(' '.join(name for name in __cpu_dispatch__ if __cpu_features__.get(name)))
"""


def run(script, **extra):
    env = {k: v for k, v in os.environ.items() if k != 'NPY_DISABLE_CPU_FEATURES'}
    return subprocess.run([sys.executable, '-B', '-c', script, str(HERE)], env={**env, **extra},
                          stdout=subprocess.PIPE, text=True, check=True).stdout.strip()


class Portable(unittest.TestCase):
    def test_same_blocks_with_and_without_vector_code(self):
        self.assertEqual(run(ENCODE), EXPECTED)
        self.assertEqual(run(ENCODE, NPY_DISABLE_CPU_FEATURES=run(DISPATCH)), EXPECTED)


if __name__ == '__main__':
    unittest.main()
