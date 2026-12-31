"""Release guide and evidence checks, run from a source checkout."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
DOCS = ROOT / "docs"


class ReleaseDocs(unittest.TestCase):
    def test_document_punctuation(self):
        for path in (*ROOT.glob("*.md"), *DOCS.rglob("*.md")):
            with self.subTest(path=path.relative_to(ROOT)):
                lines = path.read_text(encoding="utf-8").splitlines()
                bad = [i for i, line in enumerate(lines, 1) if "\u2013" in line or "\u2014" in line]
                self.assertEqual(bad, [], "non-ASCII dashes on the listed lines")

    def test_export_whitespace(self):
        for path in (ROOT / "qa").glob("gate*/*.txt"):
            with self.subTest(path=path.relative_to(ROOT)):
                lines = path.read_bytes().splitlines()
                self.assertTrue(lines[-1].strip())
                self.assertFalse(any(line != line.rstrip() for line in lines))

    def test_release_evidence(self):
        guide = (ROOT / "README.md").read_text(encoding="utf-8")
        self.assertIn("## Release testing", guide)
        self.assertIn("(docs/test-log.md)", guide)
        self.assertTrue((DOCS / "test-log.md").is_file())
        self.assertFalse(list(DOCS.glob("release-sweep-*.md")))
        progress = (DOCS / "PROGRESS.md").read_text(encoding="utf-8")
        self.assertRegex(progress, r"^# [^\n]+\s+## \d{4}-\d{2}-\d{2}")


if __name__ == "__main__":
    unittest.main()
