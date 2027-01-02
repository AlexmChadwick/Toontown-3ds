#!/usr/bin/env python3
"""SHA-256 of a makerom CIA content section.

makerom writes random values into the ticket and the TMD on every run, so a
whole-file CIA hash differs on each packaging of the same inputs. The content
section, everything after the header, certificate chain, ticket and TMD (each
64-byte aligned), is stable. This tool prints the whole-file size and SHA-256
for comparison plus the content offset, content size and content SHA-256.

    python3 -I tools/dev/cia_content_sha256.py file.cia [more.cia ...]

Exit code 0 when every file parsed, 1 otherwise.
"""
import hashlib
import struct
import sys


def align64(n):
    return (n + 63) & ~63


def content_offset(cia):
    """Byte offset where the content section starts, or raise ValueError."""
    if len(cia) < 0x20:
        raise ValueError("file too small for a CIA header")
    header, _type, _version, cert, ticket, tmd = struct.unpack_from("<IHHIII", cia, 0)
    offset = align64(header) + align64(cert) + align64(ticket) + align64(tmd)
    if offset + 0x104 > len(cia):
        raise ValueError("content offset past end of file")
    if cia[offset + 0x100:offset + 0x104] != b"NCCH":
        raise ValueError("no NCCH magic at the content offset, not a makerom CIA")
    return offset


def report(name, cia):
    offset = content_offset(cia)
    content = cia[offset:]
    print(f"{name}:")
    print(f"  whole file: {len(cia)} bytes")
    print(f"  whole file sha256: {hashlib.sha256(cia).hexdigest()}")
    print(f"  content offset: {offset}")
    print(f"  content section: {len(content)} bytes")
    print(f"  content section sha256: {hashlib.sha256(content).hexdigest()}")


def main(argv):
    if len(argv) < 2:
        print("usage: python3 -I tools/dev/cia_content_sha256.py file.cia [more.cia ...]",
              file=sys.stderr)
        return 2
    rc = 0
    for name in argv[1:]:
        try:
            with open(name, "rb") as f:
                cia = f.read()
            report(name, cia)
        except (OSError, ValueError) as e:
            print(f"{name}: error: {e}", file=sys.stderr)
            rc = 1
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv))
