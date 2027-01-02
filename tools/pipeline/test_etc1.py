"""ETC1 output must not depend on the CPU that runs the bake."""
import os
from pathlib import Path
import subprocess
import sys
import unittest
from unittest.mock import patch

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import etc1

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

    def test_repeated_blocks_match_direct_encoding(self):
        rng = np.random.default_rng(4)
        tiles = np.clip(rng.integers(0, 256, (300, 1, 3)) + rng.integers(-30, 31, (300, 16, 3)), 0, 255)
        blocks = tiles.astype(np.uint8)[rng.integers(0, 300, 2500)]
        direct = np.concatenate([etc1._encode_chunk(blocks[s:s + 512]) for s in range(0, 2500, 512)])
        etc1._SEEN.clear()
        with patch.object(etc1, '_encode_chunk', wraps=etc1._encode_chunk) as encode:
            np.testing.assert_array_equal(etc1.encode_blocks(blocks, 1), direct)
            np.testing.assert_array_equal(etc1.encode_blocks(blocks[::-1], 1), direct[::-1])
            self.assertEqual(sum(len(c.args[0]) for c in encode.call_args_list), 300)
            with patch.object(etc1, '_SEEN_MAX', 10):       # a full table is dropped, not trusted
                np.testing.assert_array_equal(etc1.encode_blocks(blocks, 2), direct)


if __name__ == '__main__':
    unittest.main()
