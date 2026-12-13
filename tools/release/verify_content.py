#!/usr/bin/env python3
"""Compare a single-content, unencrypted makerom CIA against an exact RomFS tree.

Reads directly from the package. Memory is proportional to the directory index
plus a few MiB for streaming. Optional --extract PATH writes just the NCCH
title.app after verification. Hash consistency does not authenticate signatures.
"""

import argparse
import hashlib
import os
from pathlib import Path
import struct
import sys
import tempfile


CHUNK = 1024 * 1024
END = 0xFFFFFFFF
BLOCK = 4096


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def align(n, unit):
    return (n + unit - 1) // unit * unit


def read(f, offset, size):
    f.seek(offset)
    data = f.read(size)
    require(len(data) == size, f"short read at {offset:#x}")
    return data


def digest(data):
    return hashlib.sha256(data).digest()


def package(f):
    # Same section alignment as Toontown-3ds/tools/perf_test/cia_profile.py.
    h, _, _, cert, ticket, size, meta, n = struct.unpack("<IHHIIIIQ", read(f, 0, 32))
    require(h == 0x2020 and size == 0xB34, "expected a single-content makerom CIA")
    require(read(f, 32, h - 32) == b"\x80" + bytes(h - 33), "expected only content index 0")
    tmd_at = sum(align(x, 64) for x in (h, cert, ticket))
    base = tmd_at + align(size, 64)
    require(base + n + meta == os.fstat(f.fileno()).st_size, "CIA section sizes differ")
    tmd = read(f, tmd_at, size)
    require(tmd[:4] == b"\x00\x01\x00\x04" and tmd[0x1DE:0x1E0] == b"\0\1",
            "unsupported TMD format or content count")
    require(tmd[0x204:0x208] == b"\0\0\0\1" and
            digest(tmd[0x204:-48]) == tmd[0x1E4:0x204] and
            digest(tmd[-48:]) == tmd[0x208:0x228], "TMD content table hash mismatch")
    index, flags, length = struct.unpack_from(">HHQ", tmd, size - 44)
    require(index == 0 and flags & 1 == 0 and length == n, "encrypted or inconsistent content")
    header = read(f, base, 512)
    require(header[0x100:0x104] == b"NCCH" and header[0x18F] & 4, "expected unencrypted NCCH")
    require(header[0x18E] == 0 and struct.unpack_from("<I", header, 0x104)[0] * 512 == n,
            "unsupported NCCH unit or content length")
    require(tmd[0x18C:0x194] == header[0x118:0x120][::-1], "TMD and program IDs differ")
    off, length, hashed = (x * 512 for x in struct.unpack_from("<3I", header, 0x1B0))
    require(512 <= off and off + length <= n and 512 <= hashed <= length, "bad RomFS bounds")
    return base, n, tmd[-32:], base + off, length, hashed, header[0x1E0:]


def title_version(text):
    """MAJOR.MINOR.MICRO as makerom stores it in the TMD (6, 6 and 4 bits)."""
    major, minor, micro = (int(x) for x in text.split("."))
    require(major < 64 and minor < 64 and micro < 16, f"version out of range: {text}")
    return major << 10 | minor << 4 | micro


def blz_decompress(data):
    """Bottom-up LZ77 as makerom writes a compressed ExeFS .code (footer: u32 encoded length
    with the header length in its top byte, u32 extra output bytes)."""
    require(len(data) >= 8, "short compressed code")
    bounds, extra = struct.unpack_from("<II", data, len(data) - 8)
    encoded, header = bounds & 0xFFFFFF, bounds >> 24
    end = len(data) - encoded
    require(0 <= end and 8 <= header <= encoded, "bad compressed code footer")
    out = bytearray(data) + bytearray(extra)
    src, dst = len(data) - header, len(out)
    while src > end:
        src -= 1
        flags = data[src]
        for _ in range(8):
            if src <= end:
                break
            if flags & 0x80:
                require(src - 2 >= end, "truncated compressed code")
                src -= 2
                pair = data[src] | data[src + 1] << 8
                count, back = (pair >> 12) + 3, (pair & 0xFFF) + 3
                require(dst - count >= end and dst + back - 1 < len(out), "bad compressed code reference")
                for _ in range(count):
                    dst -= 1
                    out[dst] = out[dst + back]
            else:
                src -= 1
                dst -= 1
                out[dst] = data[src]
            flags = flags << 1 & 0xFF
    return bytes(out)


def exefs_code(f, base):
    """The decompressed (when the exheader says so) ExeFS .code of the NCCH at base."""
    header = read(f, base, 512)
    exheader = read(f, base + 512, 0x400)
    off, length = (x * 512 for x in struct.unpack_from("<2I", header, 0x1A0))
    require(off and length, "NCCH has no ExeFS")
    exefs = read(f, base + off, 0x200)
    for i in range(10):
        name, at, size = struct.unpack_from("<8sII", exefs, i * 16)
        if name.rstrip(b"\0") == b".code":
            code = read(f, base + off + 0x200 + at, size)
            return blz_decompress(code) if exheader[0xD] & 1 else code
    raise ValueError("ExeFS has no .code")


def identity(f, version=None, build=None):
    """Check the TMD title version and that the executable carries the build id string."""
    h, _, _, cert, ticket, size = struct.unpack("<IHHIII", read(f, 0, 20))
    tmd_at = sum(align(x, 64) for x in (h, cert, ticket))
    base = tmd_at + align(size, 64)
    if version is not None:
        found, = struct.unpack(">H", read(f, tmd_at + 0x1DC, 2))
        require(found == title_version(version), f"TMD title version {found} is not {version}")
        print(f"PASS TMD title version {version}")
    if build is not None:
        require(build.encode() + b"\0" in exefs_code(f, base), f"executable lacks build id {build}")
        print(f"PASS executable build id {build}")


def ivfc(f, start, length, hashed, expected):
    # makerom physical order: header + master hashes, L3 data, L1, L2.
    h = read(f, start, 0x60)
    magic, version, master = struct.unpack_from("<4sII", h)
    require(magic == b"IVFC" and version == 0x10000 and
            struct.unpack_from("<I", h, 0x54)[0] == 0x5C, "unsupported RomFS IVFC header")
    require(hashed == align(0x60 + master, 512) and hashed <= CHUNK, "bad master hash bounds")
    require(digest(read(f, start, hashed)) == expected, "NCCH RomFS superblock hash mismatch")
    sizes = []
    logical = 0
    for i in range(3):
        offset, count, exponent, _ = struct.unpack_from("<QQII", h, 12 + i * 24)
        require(offset == logical and exponent == 12 and count > 0, f"unsupported IVFC level {i+1}")
        sizes.append(count)
        logical += align(count, BLOCK)
    data = start + align(hashed, BLOCK)
    first = data + align(sizes[2], BLOCK)
    second = first + align(sizes[0], BLOCK)
    require(second + align(sizes[1], BLOCK) == start + length, "IVFC size mismatch")
    parent, available = start + 0x60, master
    for level, (at, count) in enumerate(zip((first, second, data), sizes), 1):
        padded = align(count, BLOCK)
        require(padded // BLOCK * 32 == available, f"bad IVFC level {level} hash count")
        for off in range(0, padded, CHUNK):
            buf = memoryview(read(f, at + off, min(CHUNK, padded - off)))
            hashes = read(f, parent + off // BLOCK * 32, len(buf) // BLOCK * 32)
            for i in range(0, len(buf), BLOCK):
                j = i // BLOCK * 32
                if digest(buf[i:i + BLOCK]) != hashes[j:j + 32]:
                    raise ValueError(f"IVFC level {level} block {(off+i)//BLOCK} hash mismatch")
        parent, available = at, count
    return data, sizes[2]


def table(f, base, bounds, directory):
    # libctru include/3ds/romfs.h: pointers are relative byte offsets, not indices.
    hash_off, hash_size, record_off, record_size = bounds
    require(hash_size and hash_size % 4 == 0, "invalid hash table size")
    raw = read(f, base + record_off, record_size)
    layout = struct.Struct("<6I" if directory else "<IIQQII")
    entries = {}
    at = 0
    while at < record_size:
        parent, sibling, a, b, link, n = layout.unpack_from(raw, at)
        end = at + layout.size + n
        require(n % 2 == 0 and align(end, 4) <= record_size, "bad UTF-16 name length")
        name_raw = raw[at + layout.size:end]
        name = name_raw.decode("utf-16-le")
        if directory and at == 0:
            require(not name and parent == 0 and sibling == END, "bad root")
        else:
            require(name not in ("", ".", "..") and "/" not in name and "\0" not in name,
                    f"invalid RomFS name {name!r}")
        key = parent ^ 0x075BCD15
        for (unit,) in struct.iter_unpack("<H", name_raw):
            key = (((key >> 5) | (key << 27)) ^ unit) & END
        entries[at] = (parent, sibling, a, b, name, link, key % (hash_size // 4))
        at = align(end, 4)
    seen = set()
    heads = read(f, base + hash_off, hash_size)
    for bucket, (ptr,) in enumerate(struct.iter_unpack("<I", heads)):
        while ptr != END:
            require(ptr in entries and ptr not in seen, "bad hash link or cycle")
            seen.add(ptr)
            entry = entries[ptr]
            require(entry[6] == bucket, f"wrong lookup bucket for {entry[4]!r}")
            ptr = entry[5]
    require(len(seen) == len(entries), "unindexed RomFS records")
    return entries


def inventory(f, base, length):
    fields = struct.unpack("<10I", read(f, base, 40))
    payload = fields[9]
    require(fields[0] == 40 and 40 <= payload <= min(length, 64 * CHUNK), "bad RomFS header")
    cursor = 40
    for off, size in zip(fields[1:9:2], fields[2:9:2]):
        require(cursor <= off <= off + size <= payload, "overlapping or oversized RomFS tables")
        cursor = off + size
    dirs = table(f, base, fields[1:5], True)
    files = table(f, base, fields[5:9], False)
    require(0 in dirs, "missing root directory")
    pending = [(0, "")]
    paths = {"": None}
    while pending:
        parent, prefix = pending.pop()
        entry = dirs.pop(parent)
        for directory, records, ptr in [(True, dirs, entry[2]), (False, files, entry[3])]:
            while ptr != END:
                require(ptr in records, f"bad child or sibling link under {prefix!r}")
                item = records[ptr]
                path = prefix + item[4]
                require(item[0] == parent and path not in paths, f"duplicate or bad parent for {path!r}")
                if directory:
                    paths[path] = None
                    pending.append((ptr, path + "/"))
                else:
                    del records[ptr]
                    offset, n = item[2:4]
                    require(offset + n <= length - payload, f"out-of-range payload {path!r}")
                    paths[path] = (base + payload + offset, n)
                ptr = item[1]
    require(not dirs and not files, "orphaned directory or file records")
    del paths[""]
    return paths


def compare(f, stage, paths):
    require(stage.is_dir() and not stage.is_symlink(), "expected a real RomFS staging directory")
    pending = [(stage, "")]
    jobs = []
    directories = 0
    while pending:
        folder, prefix = pending.pop()
        with os.scandir(folder) as listing:
            for entry in listing:
                name = prefix + entry.name
                require(name in paths, f"missing from RomFS: {name!r}")
                record = paths.pop(name)
                if entry.is_dir(follow_symlinks=False):
                    require(record is None, f"expected directory: {name!r}")
                    pending.append((entry.path, name + "/"))
                    directories += 1
                else:
                    require(entry.is_file(follow_symlinks=False) and record is not None,
                            f"expected regular file: {name!r}")
                    offset, count = record
                    require(entry.stat().st_size == count, f"size mismatch: {name!r}")
                    jobs.append((offset, count, name))
    if paths:
        raise ValueError(f"extra RomFS entries: {len(paths)}, e.g. {next(iter(paths))!r}")
    end = total = 0
    for offset, count, name in sorted(jobs):
        require(offset >= end, f"overlapping file data: {name!r}")
        with (stage / name).open("rb") as src:
            for done in range(0, count, CHUNK):
                size = min(CHUNK, count - done)
                if read(f, offset + done, size) != src.read(size):
                    raise ValueError(f"byte mismatch: {name!r} in chunk at {done}")
            require(not src.read(1), f"size changed: {name!r}")
        end = offset + count
        total += count
    return len(jobs), directories, total


def verify(f, stage, extract=None):
    base, n, expected, *rom = package(f)
    info = compare(f, stage, inventory(f, *ivfc(f, *rom)))
    # Optional extraction reuses the content hash pass. Link only after the
    # streamed bytes match the TMD. Never replace an existing output.
    if extract is not None:
        require(not os.path.lexists(extract), f"output already exists: {extract}")
        require(stage.resolve() not in extract.resolve().parents, "keep extraction outside staging")
    sha = hashlib.sha256()
    out = tempfile.NamedTemporaryFile(dir=extract.parent) if extract is not None else None
    try:
        for pos in range(0, n, CHUNK):
            buf = read(f, base + pos, min(n - pos, CHUNK))
            sha.update(buf)
            if out is not None:
                out.write(buf)
        require(sha.digest() == expected, "TMD content SHA-256 mismatch")
        if out is not None:
            out.flush()
            os.link(out.name, extract)
    finally:
        if out is not None:
            out.close()
    print(f"PASS RomFS: {info[0]} files, {info[1]} subdirectories, {info[2]} payload bytes")
    print(f"PASS TMD, NCCH RomFS and IVFC hashes. NCCH: {n} bytes, SHA-256 {sha.hexdigest()}")
    if extract is not None:
        print(f"Extracted {extract}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cia", type=Path)
    parser.add_argument("stage", type=Path, help="exact RomFS root, including empty directories")
    parser.add_argument("--extract", type=Path, metavar="PATH", help="also write a new title.app")
    parser.add_argument("--version", metavar="X.Y.Z", help="require this TMD title version")
    parser.add_argument("--build", metavar="ID", help="require this build id in the ExeFS code")
    args = parser.parse_args()
    try:
        with args.cia.open("rb") as source:
            verify(source, args.stage, args.extract)
            identity(source, args.version, args.build)
    except (ValueError, OSError, struct.error) as exc:
        sys.exit(f"FAIL {exc}")
