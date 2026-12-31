import re
import unittest
from collections import Counter
from pathlib import Path

DOCS = Path(__file__).resolve().parents[1] / "docs"
AUDIT = (DOCS / "feature-gap-3ds.md").read_text()


class FeatureAudit(unittest.TestCase):
    def test_scope_and_ratings(self):
        counts = Counter(re.findall(r"^\| [^|]+ \| (Implemented|Partial|Missing) \|", AUDIT, re.M))
        self.assertEqual(sum(counts.values()), 109)
        for status in ("Implemented", "Partial", "Missing"):
            self.assertEqual(AUDIT.count(f"{counts[status]} {status}"), 1)
        self.assertEqual(AUDIT.count("#entry-authority-and-departure"), 1)
        self.assertNotIn("Changes since the audit", AUDIT)
        self.assertNotIn("At baseline", AUDIT)


if __name__ == "__main__":
    unittest.main()
