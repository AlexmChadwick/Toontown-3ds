#!/usr/bin/env python3
"""Repo hygiene gate: ASCII dash rule and pinned .dc checksums.

Scans every tracked text file for em dashes (U+2014) and en dashes
(U+2013), and verifies each tracked .dc file against the SHA-256
manifest in tools/hygiene_test/dc_sha256.txt. Binary files and the
pinned upstream submodules under ref/ are skipped. Run from the repo
root; tools/hygiene_test/run.sh does that for you.
"""

import hashlib
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
MANIFEST = ROOT / 'tools' / 'hygiene_test' / 'dc_sha256.txt'
BANNED = {
    '\u2013': ('en dash', 'U+2013'),
    '\u2014': ('em dash', 'U+2014'),
}
SNIFF = 8192


def tracked_files():
    out = subprocess.run(
        ['git', 'ls-files', '-s', '-z'], cwd=ROOT,
        check=True, capture_output=True).stdout
    for entry in out.decode('utf-8').split('\0'):
        if not entry:
            continue
        meta, path = entry.split('\t', 1)
        mode = meta.split(' ', 1)[0]
        if mode == '160000':
            continue  # submodule gitlink
        if path.startswith('ref/'):
            continue  # pinned upstream submodules
        yield path


def is_text(data):
    if b'\0' in data[:SNIFF]:
        return False
    try:
        data.decode('utf-8')
    except UnicodeDecodeError:
        return False
    return True


def check_dashes():
    bad = []
    scanned = 0
    for rel in tracked_files():
        data = (ROOT / rel).read_bytes()
        if not data or not is_text(data):
            continue
        scanned += 1
        for lineno, line in enumerate(data.decode('utf-8').splitlines(), 1):
            for ch, (name, codepoint) in BANNED.items():
                col = line.find(ch)
                if col >= 0:
                    bad.append((rel, lineno, col + 1, name, codepoint, line.strip()))
    return scanned, bad


def check_dc():
    pinned = {}
    for line in MANIFEST.read_text(encoding='utf-8').splitlines():
        line = line.strip()
        if not line or line.startswith('#'):
            continue
        digest, rel = line.split(None, 1)
        pinned[rel.strip()] = digest
    problems = []
    seen = set()
    for rel in tracked_files():
        if not rel.endswith('.dc'):
            continue
        seen.add(rel)
        want = pinned.get(rel)
        if want is None:
            problems.append(f'{rel}: not pinned in tools/hygiene_test/dc_sha256.txt')
            continue
        got = hashlib.sha256((ROOT / rel).read_bytes()).hexdigest()
        if got != want:
            problems.append(f'{rel}: sha256 {got} != pinned {want}')
    for rel in sorted(pinned):
        if rel not in seen:
            problems.append(f'{rel}: pinned but not a tracked .dc file')
    return len(seen), problems


def main():
    scanned, bad = check_dashes()
    for rel, lineno, col, name, codepoint, line in bad:
        print(f'{rel}:{lineno}:{col}: {name} {codepoint}: {line[:100]}')
    ndc, problems = check_dc()
    for problem in problems:
        print(f'dc: {problem}')
    if bad or problems:
        print(f'hygiene: FAIL ({len(bad)} dash hits, {len(problems)} dc problems)')
        return 1
    print(f'hygiene: PASS ({scanned} text files dash-free, {ndc} .dc checksums match)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
