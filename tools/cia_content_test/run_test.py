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
OFFSET = mod.align64(HEADER) + mod.align64(CERT) + mod.align64(TICKET) + mod.align64(TMD)
CONTENT = 0x1000


def build_cia(ticket_fill=0xAB):
    out = bytearray()
    head = bytearray(b"\x00" * HEADER)
    struct.pack_into("<IHHIII", head, 0, HEADER, 0, 0, CERT, TICKET, TMD)
    out += head
    out += b"\x00" * (mod.align64(HEADER) - HEADER)
    for size, fill in ((CERT, 0x11), (TICKET, ticket_fill), (TMD, 0x22)):
        out += bytes([fill]) * size
        out += b"\x00" * (mod.align64(size) - size)
    content = bytearray(b"\x00" * 0x100) + b"NCCH" + bytes(range(256)) * ((CONTENT - 0x104) // 256 + 1)
    out += content[:CONTENT]
    assert len(out) == OFFSET + CONTENT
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

        # Direct parse: offset and both hashes.
        assert mod.content_offset(cia) == OFFSET
        content = cia[OFFSET:]
        assert hashlib.sha256(content).hexdigest() == hashlib.sha256(cia[OFFSET:]).hexdigest()

        # CLI on a valid file: exit 0 and the measured values in the output.
        res = run_tool(good)
        assert res.returncode == 0, res.stderr
        assert f"content offset: {OFFSET}" in res.stdout
        assert f"content section: {CONTENT} bytes" in res.stdout
        assert f"content section sha256: {hashlib.sha256(content).hexdigest()}" in res.stdout
        assert f"whole file sha256: {hashlib.sha256(cia).hexdigest()}" in res.stdout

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

        # No NCCH magic at the content offset: exit 1 with an error.
        bad = temp / "bad.cia"
        bad.write_bytes(cia[:OFFSET + 0x100] + b"XXXX" + cia[OFFSET + 0x104:])
        res = run_tool(bad)
        assert res.returncode == 1
        assert "no NCCH magic" in res.stderr

        # Truncated header and missing file: exit 1.
        tiny = temp / "tiny.cia"
        tiny.write_bytes(b"\x00" * 8)
        assert run_tool(tiny).returncode == 1
        assert run_tool(temp / "missing.cia").returncode == 1

        # No arguments: usage error, exit 2.
        assert run_tool().returncode == 2

    print("cia_content_sha256: offset, hashes, ticket randomization and error cases ok")


if __name__ == "__main__":
    main()
