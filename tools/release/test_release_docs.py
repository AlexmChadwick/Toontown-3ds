"""Release guide and evidence checks, run from a source checkout."""
import hashlib
import io
from pathlib import Path
import platform
import shutil
import subprocess
import tarfile
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
DOCS = ROOT / "docs"


class ReleaseDocs(unittest.TestCase):
    def release_bake(self, zones_match=True):
        """Record calls from the actual shell recipe without needing game art or a server."""
        with tempfile.TemporaryDirectory(prefix="release inputs ") as tmp:
            root = Path(tmp)
            for directory in ("ref/resources/phase_3", "ref/open-toontown/toontown",
                              "tools/pipeline", "tools/release", ".venv/bin"):
                (root / directory).mkdir(parents=True)
            for path in ("tools/pipeline/bake_sd_all.sh", "tools/release/required_paths_v1.txt"):
                shutil.copy(ROOT / path, root / path)
            stub = root / ".venv/bin/python"
            stub.write_text('#!/bin/sh\necho "$@" >> calls\n'
                            'echo "world=$TT_ATLAS_WORLD_DETAIL ttc=$TT_ATLAS_TTC_DETAIL zones=$TT_DETAIL_ZONES $@" >> environment\n'
                            'case "$*" in *street_catalog*) echo 1000 20000;; '
                            f'*test_near_detail*) exit {0 if zones_match else 1};; esac\n')
            stub.chmod(0o755)
            server = root / "server python"
            shutil.copy(stub, server)
            shutil.copy(stub, root / ".venv/bin/ffmpeg")
            result = subprocess.run(["bash", "tools/pipeline/bake_sd_all.sh", "--release"], cwd=root,
                                    env={"PATH": f"{stub.parent}:/usr/bin:/bin", "TT_SERVER_PY": str(server)}, text=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
            self.assertIn(result.returncode, (0, 3), result.stdout)
            return (root / "calls").read_text(), (root / "environment").read_text().splitlines(), result.returncode

    def test_release_recipe(self):
        guide = (ROOT / "README.md").read_text(encoding="utf-8")
        self.assertNotIn("Status: **Phase 1**", guide)
        recipe = guide.split("## Bake the SD data set", 1)[1].split("\n## ", 1)[0]
        self.assertNotIn("536", recipe)
        self.assertIn("539 interiors", recipe)
        self.assertIn("bash tools/pipeline/bake_sd_all.sh --release", recipe)
        self.assertIn("numpy==", guide)
        self.assertIn("pillow==", guide)
        self.assertNotIn("verified zones", guide)
        calls, environment, status = self.release_bake()
        self.assertEqual(status, 0)
        # A finished bake whose zones differ from the reference must not pass.
        self.assertEqual(self.release_bake(zones_match=False)[2], 3)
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
        self.assertIn("stage_game.py --check", calls.splitlines()[-2])
        self.assertIn("test_near_detail.py", calls.splitlines()[-1])
        self.assertIn("zones=sdmc-out/3ds/toontown3ds/data/zones ", environment[-1])

    @unittest.skipUnless(platform.system() == "Linux" and platform.machine() == "x86_64", "Linux x86_64 setup")
    def test_setup_checks_the_packaged_micromamba(self):
        script = (ROOT / "tools/server/setup_linux.sh").read_text(encoding="utf-8")
        pinned = "701f39c06f8e6a670a0e186c8479b9e5c0502a2f0cda6cef65d83bdd2875e8bd"
        self.assertIn(pinned, script)
        binary = b"#!/bin/sh\necho \"$@\" > \"$0.args\"\nexit 42\n"
        for accepted in (True, False):
            with self.subTest(accepted=accepted), tempfile.TemporaryDirectory(prefix="setup ") as tmp:
                root = Path(tmp)
                (root / "bin").mkdir()
                setup = root / "setup_linux.sh"
                setup.write_text(script.replace(pinned, hashlib.sha256(binary).hexdigest()) if accepted else script)
                with tarfile.open(root / "package", "w:bz2") as package:
                    entry = tarfile.TarInfo("bin/micromamba")
                    entry.size = len(binary)
                    package.addfile(entry, io.BytesIO(binary))
                curl = root / "bin/curl"
                curl.write_text(f"#!/bin/sh\necho \"$@\" >> '{root}/downloads'\ncp '{root}/package' \"$3\"\n")
                curl.chmod(0o755)
                result = subprocess.run(["bash", str(setup)], env={"PATH": f"{root}/bin:/usr/bin:/bin"},
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, check=False)
                downloads = (root / "downloads").read_text().splitlines()
                self.assertEqual(len(downloads), 1)
                self.assertIn("https://conda.anaconda.org/conda-forge/linux-64/micromamba-2.10.0-0.tar.bz2",
                              downloads[0])
                installed = root / ".deps/micromamba"
                self.assertEqual(result.returncode, 42 if accepted else 1, result.stdout)
                self.assertEqual(installed.is_file(), accepted)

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
