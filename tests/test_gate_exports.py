"""Check the text files shipped with both display comparisons."""
from pathlib import Path
import unittest


class GateExports(unittest.TestCase):
    def test_whitespace(self):
        root = Path(__file__).resolve().parents[1] / "qa"
        for gate in ("gate1", "gate2"):
            for name in ("HEADER.txt", "gate.txt", "old-log.txt", "new-log.txt"):
                with self.subTest(gate=gate, file=name):
                    lines = (root / gate / name).read_text().splitlines()
                    self.assertTrue(lines[-1].strip())
                    for number, line in enumerate(lines, 1):
                        self.assertEqual(line, line.rstrip(), f"line {number}")


if __name__ == "__main__":
    unittest.main()
