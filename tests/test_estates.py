#!/usr/bin/env python3
import importlib.util, os, pathlib, struct, sys

ROOT = pathlib.Path(__file__).resolve().parents[1]


def upstream_root():
    """ref/open-toontown, or ref/ref/open-toontown in an agent worktree; TT_UPSTREAM overrides."""
    if os.environ.get("TT_UPSTREAM"):
        return pathlib.Path(os.environ["TT_UPSTREAM"])
    for path in (ROOT / "ref" / "open-toontown", ROOT / "ref" / "ref" / "open-toontown"):
        if (path / "toontown").is_dir():
            return path
    return ROOT / "ref" / "open-toontown"


dc = ROOT / "source/net/dc_generated.h"
text = dc.read_text()
assert "547155168u" in text
assert "namespace DistributedEstate" in text
assert "namespace DistributedPet" in text
assert "namespace DistributedCloset" in text
assert "sendClosetDNA" in (ROOT / "source/net/client.h").read_text()

upstream = upstream_root()
spec = importlib.util.spec_from_file_location("petdna", upstream / "toontown/pets/PetDNA.py")
mod = importlib.util.module_from_spec(spec)
sys.path.insert(0, str(upstream))
try:
    spec.loader.exec_module(mod)
except Exception:
    # The table source is still checked directly when Panda imports are unavailable.
    source = (upstream / "toontown/pets/PetDNA.py").read_text()
    assert "NumFields = 9" in source and "'body': 4" in source
else:
    assert mod.NumFields == 9 and mod.Fields["body"] == 4
sys.path.insert(0, str(ROOT / "tools/pipeline"))
import tz
asset_dir = ROOT / "sdmc-out/3ds/toontown3ds/data/estate"
tz_files = list(asset_dir.glob("*.tz"))
if tz_files:
    for path in tz_files:
        tz.validate(path.read_bytes())
print("estate DC declarations and upstream PetDNA contract: PASS")
