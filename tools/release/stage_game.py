"""Stage the complete game in a fresh RomFS without touching developer files."""
import argparse
from pathlib import Path
import shutil
import struct

ZONES = (1000, 1100, 1200, 1300, 2000, 2100, 2200, 2300, 3000, 3100, 3200, 3300,
         4000, 4100, 4200, 4300, 5000, 5100, 5200, 5300, 6000, 8000, 9000, 9100,
         9200, 10000, 10100, 11000, 11100, 11200, 12000, 12100, 13000, 13100,
         13200, 17000, 20000)
STREETS = (1100, 1200, 1300, 2100, 2200, 2300, 3100, 3200, 3300, 4100, 4200,
           4300, 5100, 5200, 5300, 9100, 9200)
# GolfGlobals.HoleInfo indexes layouts, including alternate blockers on
# the same terrain. The older 18 holeN files do not satisfy these paths.
GOLF_HOLES = range(36)
GROUPS = set("""animprops audio boss butterfly chars clerks cogbldg cogdo estate
factory fishing golf interiors level minigames mint props racing stage suit toon zones""".split())
FORMATS = set(""".gph .tta .ttm .jnt .ttc .tlf .tz .tmap .tsnd .box .tcb .tlv .ttx
.pts .kkd .trc .tcp .tsp .tsb .tap .thq .ttp .bcfnt .tmz .trt""".split())
TABLES = set("""boss/ceo_scene.bin boss/cfo_npcs.bin boss/cj_npcs.bin boss/cj_scene.bin
boss/vp_npcs.bin boss/vp_scene.bin cogbldg/suit_exterior.bin cogdo/maze_cells.bin
cogdo/maze_coolers.bin cogdo/points.bin cogdo/shop_owners.bin estate/estate_spec.bin
factory/level_spec.bin mint/room_spec.bin stage/room_spec.bin""".split())
ANCHORS = {f"boss/{boss}_lobby_anchor.txt" for boss in ("ceo", "cfo", "cj", "vp")}


# Release inputs come from the reviewed bake, never from the package candidate.
# The TTC boot anchors come from zones/2000.pts. Only pooled rooms need textures.ttp.
def required_paths():
    manifest = Path(__file__).with_name("required_paths_v1.txt")
    roots = {"data": set(), "baked": set()}
    for path in manifest.read_text(encoding="utf-8").splitlines():
        root, _, name = path.partition("/")
        if root not in roots or not name or name in roots[root]:
            raise ValueError(f"invalid release path: {path}")
        roots[root].add(name)
    if not all(roots.values()):
        raise ValueError("empty release manifest")
    return roots["data"], roots["baked"]


REQUIRED, BOOT = required_paths()


def assets(root, boot=False):
    if root.is_symlink() or not root.is_dir():
        raise ValueError(f"expected asset directory: {root}")
    files = {}
    for path in sorted(root.rglob("*")):
        rel = path.relative_to(root)
        if path.is_symlink():
            raise ValueError(f"unexpected symlink: {path}")
        if path.is_dir() or path.suffix in {".json", ".paths"} or path.name == ".DS_Store":
            continue
        if {"before", "repeat", "battle-only-test"}.intersection(rel.parts):
            continue
        if not boot and rel.as_posix() != "suits/suit_heads.ttm" and (
                rel.parts[0] not in GROUPS or "data" in rel.parts):
            raise ValueError(f"unexpected asset group: {rel}")
        if path.suffix not in FORMATS and rel.as_posix() not in ANCHORS | TABLES:
            raise ValueError(f"unexpected asset: {rel}")
        if not path.is_file() or not path.stat().st_size:
            raise ValueError(f"invalid asset: {rel}")
        files[rel.as_posix()] = path
    return files


def validate(files):
    missing = REQUIRED.difference(files)
    if missing:
        raise ValueError(f"incomplete game data, missing {len(missing)} including {min(missing)}")
    for hole in GOLF_HOLES:
        with files[f"golf/hole_{hole}.ttm"].open("rb") as f:
            if f.read(4) != b"TTM1":
                raise ValueError(f"invalid golf terrain {hole}")
        physics = files[f"golf/hole_{hole}.gph"]
        with physics.open("rb") as f:
            header = f.read(12)
        if len(header) != 12:
            raise ValueError(f"short golf header {hole}")
        magic, version, _, count = struct.unpack("<4sHHI", header)
        if (magic != b"GPH1" or version != 1 or not 0 < count <= 20000
                or physics.stat().st_size != 12 + count * 40):
            raise ValueError(f"invalid golf physics {hole}")
    rooms = [{p.stem for p in map(Path, files)
              if p.parent == Path("interiors") and p.suffix == ext and p.stem.isdecimal()}
             for ext in (".ttm", ".ttc", ".pts")]
    if not rooms[0] == rooms[1] == rooms[2]:
        raise ValueError("incomplete interior set")
    # Model::load opens the sibling texture pool only for a v2 mesh.
    pooled = False
    for room in rooms[0]:
        with files[f"interiors/{room}.ttm"].open("rb") as f:
            header = f.read(6)
        if header not in (b"TTM1\x01\0", b"TTM1\x02\0"):
            raise ValueError(f"invalid interior model {room}")
        pooled |= header == b"TTM1\x02\0"
    if pooled:
        pool = files.get("interiors/textures.ttp")
        if pool is None:
            raise ValueError("pooled interiors need interiors/textures.ttp")
        with pool.open("rb") as f:
            header = f.read(32)
        if (len(header) != 32 or header[:8] != b"TTP1\x01\0\0\0"
                or struct.unpack_from("<I", header, 12)[0] != pool.stat().st_size):
            raise ValueError("invalid interiors/textures.ttp")
    for zone in ZONES:
        with files[f"zones/{zone}.tz"].open("rb") as f:
            header = f.read(12)
            if len(header) != 12:
                raise ValueError(f"short zone header {zone}")
            magic, version, _, number = struct.unpack("<4sHHI", header)
            if zone == 2000 and version != 3:
                raise ValueError("expected current TTC scenery")
            if magic != b"TZ01" or number != zone or version not in (2, 3):
                raise ValueError(f"invalid zone {zone}")


def checked_assets(data, baked):
    files = assets(data)
    validate(files)
    boot = assets(baked, boot=True)
    missing = BOOT.difference(boot)
    if missing:
        raise ValueError(f"incomplete boot assets, missing {len(missing)} including {min(missing)}")
    # Place always reads this boot path, including when the zone streams from data.
    boot["ttc_sz.pts"] = files["zones/2000.pts"]
    return files, boot


def stage(data, baked, dest):
    files, boot = checked_assets(data, baked)
    dest.mkdir()
    for group, entries in (("baked", boot), ("data", files)):
        for name, path in entries.items():
            target = dest / group / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, target)
    (dest / "full-game").write_text("1\n")
    print(f"RomFS: {len(files)} game files, {len(boot)} boot files, full-game marker")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="validate the release inputs without copying")
    parser.add_argument("data", type=Path)
    parser.add_argument("dest", type=Path, nargs="?")
    args = parser.parse_args()
    baked = Path(__file__).resolve().parents[2] / "romfs/baked"
    if args.check and args.dest is None:
        files, boot = checked_assets(args.data, baked)
        print(f"Validated {len(files)} game files and {len(boot)} boot files")
    elif not args.check and args.dest is not None:
        stage(args.data, baked, args.dest)
    else:
        parser.error("specify --check or a staging destination")
