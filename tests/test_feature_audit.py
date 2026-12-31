import re
import unittest
from collections import Counter
from pathlib import Path

DOCS = Path(__file__).resolve().parents[1] / "docs"
AUDIT = (DOCS / "feature-gap-3ds.md").read_text()


class FeatureAudit(unittest.TestCase):
    def test_battle_buttons(self):
        guide = (DOCS / "design/pad_navigation.md").read_text()
        for action, target in (("Fire", "Cog"), ("SOS", "card")):
            row = next(line for line in guide.splitlines() if line.startswith(f"| Battle | {action} |"))
            controls = row.split("|")[-2]
            for button in ("D-Pad", "A ", "B ", target):
                self.assertIn(button, controls)
            if action == "SOS":
                self.assertIn("L or R", controls)

    def test_audit_links(self):
        self.assertFalse(list(DOCS.glob("qa-fixes-*-gap.md")))
        for page in ("feature-gap-3ds.md", "test-log.md"):
            for link in re.findall(r"\]\(([^):#]+\.md)(?:#[^)]*)?\)", (DOCS / page).read_text()):
                self.assertTrue((DOCS / link).is_file(), link)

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
