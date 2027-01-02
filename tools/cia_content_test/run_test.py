#!/usr/bin/env python3
"""Host test for tools/dev/cia_content_sha256.py on synthetic CIA files."""
import hashlib
import importlib.util
import pathlib
import struct
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOL = ROOT / "tools" / "dev" / "cia_content_sha256.py"

spec = importlib.util.spec_from_file_location("cia_content_sha256", TOOL)
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)

HEADER = 0x2020
CERT = 0x400
TICKET = 0x350
TMD = 0x500
META = 0x400
CONTENT = 0x1000
# Literal 64-byte padded section sizes, not the tool's own align64: the test
# must fail if the tool's alignment ever changes. Padded header 0x2040, cert
# 0x400, ticket 0x380, TMD 0x500.
PADDED_HEADER = 0x2040
PADDED_CERT = 0x400
PADDED_TICKET = 0x380
PADDED_TMD = 0x500
OFFSET = PADDED_HEADER + PADDED_CERT + PADDED_TICKET + PADDED_TMD
assert OFFSET == 11456


def build_cia(ticket_fill=0xAB, meta_fill=0x77, declared_units=None, meta_first=False):
    out = bytearray()
    head = bytearray(b"\x00" * HEADER)
    struct.pack_into("<IHHIII", head, 0, HEADER, 0, 0, CERT, TICKET, TMD)
    struct.pack_into("<I", head, 0x14, META)
    out += head
    out += b"\x00" * (PADDED_HEADER - HEADER)
    for size, padded, fill in ((CERT, PADDED_CERT, 0x11),
                               (TICKET, PADDED_TICKET, ticket_fill),
                               (TMD, PADDED_TMD, 0x22)):
        out += bytes([fill]) * size
        out += b"\x00" * (padded - size)
    assert len(out) == OFFSET
    # Content NCCH: signature area, magic at +0x100, declared size at +0x104
    # in 0x200-byte units, then filler.
    ncch = bytearray(b"\x00" * 0x100) + b"NCCH"
    units = declared_units if declared_units is not None else CONTENT // 0x200
    ncch += struct.pack("<I", units)
    ncch += bytes(range(256)) * ((CONTENT - 0x108) // 256 + 1)
    ncch = ncch[:CONTENT]
    if meta_first:
        # Meta section before the content, a layout makerom does not write.
        out += bytes([meta_fill]) * META
        out += ncch
    else:
        out += ncch
        # Trailing meta section, excluded from the content hash.
        out += bytes([meta_fill]) * META
    return bytes(out)


def run_tool(*names):
    return subprocess.run([sys.executable, "-I", str(TOOL), *map(str, names)],
                          capture_output=True, text=True)


def main():
    with tempfile.TemporaryDirectory() as temp:
        temp = pathlib.Path(temp)
        cia = build_cia()
        good = temp / "good.cia"
        good.write_bytes(cia)

        # Direct parse: offset, declared size and both hashes.
        assert mod.content_section(cia) == (OFFSET, CONTENT)
        content = cia[OFFSET:OFFSET + CONTENT]

        # CLI on a valid file: exit 0 and the measured values in the output.
        res = run_tool(good)
        assert res.returncode == 0, res.stderr
        assert f"content offset: {OFFSET}" in res.stdout
        assert f"content section: {CONTENT} bytes" in res.stdout
        assert f"content section sha256: {hashlib.sha256(content).hexdigest()}" in res.stdout
        assert f"whole file sha256: {hashlib.sha256(cia).hexdigest()}" in res.stdout
        assert f"trailing meta section: {META} bytes (excluded)" in res.stdout

        # Different ticket bytes: whole-file hash changes, content hash does not.
        other = temp / "other.cia"
        other.write_bytes(build_cia(ticket_fill=0xCD))
        res = run_tool(good, other)
        assert res.returncode == 0, res.stderr
        lines = [l for l in res.stdout.splitlines() if "sha256" in l]
        whole = [l for l in lines if "whole file" in l]
        sect = [l for l in lines if "content section" in l]
        assert whole[0] != whole[1], "whole-file hashes must differ"
        assert sect[0] == sect[1], "content-section hashes must match"

        # Different meta tail bytes: whole-file hash changes, content hash does not.
        meta_other = temp / "meta_other.cia"
        meta_other.write_bytes(build_cia(meta_fill=0x88))
        res = run_tool(good, meta_other)
        assert res.returncode == 0, res.stderr
        lines = [l for l in res.stdout.splitlines() if "sha256" in l]
        assert [l for l in lines if "whole file" in l][0] != [l for l in lines if "whole file" in l][1]
        assert [l for l in lines if "content section" in l][0] == [l for l in lines if "content section" in l][1]

        # No NCCH magic at the content offset: exit 1 with an error.
        bad = temp / "bad.cia"
        bad.write_bytes(cia[:OFFSET + 0x100] + b"XXXX" + cia[OFFSET + 0x104:])
        res = run_tool(bad)
        assert res.returncode == 1
        assert "no NCCH magic" in res.stderr

        # Declared size past end of file: exit 1 with an error.
        huge = temp / "huge.cia"
        huge.write_bytes(build_cia(declared_units=0x100000))
        res = run_tool(huge)
        assert res.returncode == 1
        assert "declared size past end of file" in res.stderr

        # Declared size 0: exit 1 with an error, not the hash of empty data.
        zero = temp / "zero.cia"
        zero.write_bytes(build_cia(declared_units=0))
        res = run_tool(zero)
        assert res.returncode == 1
        assert "declared size is 0" in res.stderr

        # Meta section before the content, a layout makerom does not write:
        # exit 1, the tool must not search past the meta section.
        meta_first = temp / "meta_first.cia"
        meta_first.write_bytes(build_cia(meta_first=True))
        res = run_tool(meta_first)
        assert res.returncode == 1
        assert "no NCCH magic" in res.stderr

        # Truncated header and missing file: exit 1.
        tiny = temp / "tiny.cia"
        tiny.write_bytes(b"\x00" * 8)
        assert run_tool(tiny).returncode == 1
        assert run_tool(temp / "missing.cia").returncode == 1

        # No arguments: usage error, exit 2.
        assert run_tool().returncode == 2

    print("cia_content_sha256: offset, declared size, hashes, randomization and error cases ok")


if __name__ == "__main__":
    main()
