"""Build a Homebrew Launcher file with the same game data as the single CIA."""
import argparse
import hashlib
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

if __package__:
    from . import stage_game
    from . import verify_content as rom
else:
    import stage_game
    import verify_content as rom


ROOT = Path(__file__).resolve().parents[2]
HEADER = struct.Struct("<4sHH9I")


def verify(package, developer, stage):
    """The make output and full build differ only from the RomFS offset onward."""
    with package.open("rb") as source, developer.open("rb") as reference:
        magic, size, reloc, *fields = HEADER.unpack(rom.read(source, 0, HEADER.size))
        smdh, length, offset = fields[-3:]
        rom.require((magic, size, reloc) == (b"3DSX", HEADER.size, 8), "unexpected 3DSX header")
        rom.require(smdh >= size and length > 0 and smdh + length == offset
                    and offset < min(package.stat().st_size, developer.stat().st_size),
                    "invalid SMDH or RomFS offsets")
        for start in range(0, offset, rom.CHUNK):
            n = min(rom.CHUNK, offset - start)
            rom.require(rom.read(source, start, n) == rom.read(reference, start, n),
                        "3DSX executable or icon differs from make output")
        paths = rom.inventory(source, offset, package.stat().st_size - offset)
        rom.require(paths.get("full-game") is not None, "missing full-game marker")
        return rom.compare(source, stage, paths)


def build(data, output):
    rom.require(output.suffix == ".3dsx", "expected a .3dsx output file")
    rom.require(not os.path.lexists(output), f"output already exists: {output}")
    rom.require(data.resolve() not in output.resolve().parents, "keep output outside the data tree")
    developer = ROOT / "toontown3ds.3dsx"
    elf = ROOT / "toontown3ds.elf"
    icon = ROOT / "toontown3ds.smdh"
    rom.require(all(p.is_file() for p in (developer, elf, icon)), "run make first")
    with tempfile.TemporaryDirectory(dir=output.parent) as folder:
        stage = Path(folder) / "romfs"
        package = Path(folder) / "full.3dsx"
        stage_game.stage(data, ROOT / "romfs/baked", stage)
        subprocess.run(["3dsxtool", str(elf), str(package), f"--smdh={icon}", f"--romfs={stage}"],
                       check=True)
        count, directories, total = verify(package, developer, stage)
        print(f"PASS executable, icon and RomFS with {count} files, {directories} directories, {total} payload bytes")
        sha = hashlib.sha256()
        with package.open("rb") as source:
            for chunk in iter(lambda: source.read(rom.CHUNK), b""):
                sha.update(chunk)
        # Publish only verified output and never overwrite a developer build.
        os.link(package, output)
        print(f"{sha.hexdigest()}  {output}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path, help="complete baked game data directory")
    parser.add_argument("output", type=Path, help="new .3dsx file on the build host")
    args = parser.parse_args()
    try:
        build(args.data, args.output)
    except (ValueError, OSError, struct.error, subprocess.CalledProcessError) as exc:
        sys.exit(f"FAIL {exc}")
