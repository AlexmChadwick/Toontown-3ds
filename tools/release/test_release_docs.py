"""Release guide and evidence checks, run from a source checkout."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
DOCS = ROOT / "docs"


class ReleaseDocs(unittest.TestCase):
    def test_release_recipe(self):
        guide = (ROOT / "README.md").read_text(encoding="utf-8")
        self.assertNotIn("Status: **Phase 1**", guide)
        recipe = guide.split("## Bake the SD data set", 1)[1].split("\n## ", 1)[0]
        self.assertNotIn("536", recipe)
        self.assertIn("539 interiors", recipe)
        self.assertIn("bash tools/pipeline/bake_sd_all.sh --release", recipe)
        # Record calls from the actual shell recipe without needing game art or a server.
        with tempfile.TemporaryDirectory(prefix="release inputs ") as tmp:
            root = Path(tmp)
            for directory in ("ref/resources/phase_3", "ref/open-toontown/toontown",
                              "tools/pipeline", "tools/release", ".venv/bin"):
                (root / directory).mkdir(parents=True)
            for path in ("tools/pipeline/bake_sd_all.sh", "tools/release/required_paths_v1.txt"):
                shutil.copy(ROOT / path, root / path)
            stub = root / ".venv/bin/python"
            stub.write_text('#!/bin/sh\necho "$@" >> calls\n'
                            'echo "world=$TT_ATLAS_WORLD_DETAIL ttc=$TT_ATLAS_TTC_DETAIL $@" >> environment\ncase "$*" in *street_catalog*) echo 1000 20000;; esac\n')
            stub.chmod(0o755)
            server = root / "server python"
            shutil.copy(stub, server)
            shutil.copy(stub, root / ".venv/bin/ffmpeg")
            result = subprocess.run(["bash", "tools/pipeline/bake_sd_all.sh", "--release"], cwd=root,
                                    env={"PATH": f"{stub.parent}:/usr/bin:/bin", "TT_SERVER_PY": str(server)}, text=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
            self.assertEqual(result.returncode, 0, result.stdout)
            calls = (root / "calls").read_text()
            environment = (root / "environment").read_text().splitlines()
        for command in ("bake_interior.py --all", "bake_interior.py --tutorial", "bake_suit_paths.py",
                        "bake_cog_exterior.py --global --zone streets", "bake_cogbldg.py",
                        "bake_golf.py --resources", "bake_golf_physics.py --resources", "bake_knock_doors.py",
                        "stage_game.py --check"):
            with self.subTest(command=command):
                self.assertIn(command, recipe)
                self.assertIn(command, calls)
        self.assertIn("bake_street.py --zone 1000 --separate-boat --resources", calls)
        self.assertIn("bake_street.py --zone 20000 --resources", calls)
        streets = [line for line in environment if "bake_street.py" in line]
        self.assertEqual(len(streets), 2)
        for line in streets:
            self.assertTrue(line.startswith("world=1 ttc=1 "), line)
        self.assertNotIn("--equipment-only", calls)
        self.assertLess(calls.index("--tutorial"), calls.index("ttm_pool.py"))
        self.assertIn("stage_game.py --check", calls.splitlines()[-1])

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
