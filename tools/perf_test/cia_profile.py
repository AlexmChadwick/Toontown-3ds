"""Check the built, unencrypted makerom CIA, not just its RSF inputs."""
import argparse
import mmap
from pathlib import Path
import struct


def check(cia):
    # CIA header, cert chain, ticket and TMD are individually 64-byte aligned.
    header, _, _, cert, ticket, tmd = struct.unpack_from("<IHHIII", cia)
    content = sum((size + 63) & ~63 for size in (header, cert, ticket, tmd))
    if cia[content + 256:content + 260] != b"NCCH":
        raise ValueError("first content is not NCCH")
    ex = content + 512
    if cia[ex + 0x20c] & 3 or cia[ex + 0x20d] & 15 or cia[ex + 0x20e] & 0xf0:
        raise ValueError("expected 268 MHz, no L2, Legacy and 64 MB")
    services = cia[ex + 0x250:ex + 0x370]
    if b"ptm:sysm" not in services:
        raise ValueError("New 3DS speedup service missing")
    if b"dsp::DSP" not in services:
        raise ValueError("DSP service missing")
    if b"ssl:C" not in services:
        raise ValueError("guest ID random service missing")
    caps = struct.unpack_from("<28I", cia, ex + 0x370)
    ranges = set(zip(caps, caps[1:]))
    if (0xff81ff00, 0xff81ff80) not in ranges:
        raise ValueError("missing DSP read/write mapping")
    if (0xff91f000, 0xff91f600) not in ranges:
        raise ValueError("missing read-only VRAM mapping for capture")
    print("CIA: 268 MHz, no L2, Legacy, 64 MB, dsp::DSP, RW 1ff00000..1ff7ffff, RO 1f000000..1f5fffff")


def check_capture(folder):
    """Check the installed CIA's offline idle and run captures from azahar_cia_test.sh."""
    from PIL import Image

    log = (folder / 'log.txt').read_text()
    emulator = (folder / 'azahar_log.txt').read_text()
    for marker in ('boot: Old 3DS', 'audio: DSP memory mapped', 'autotest: finished'):
        if marker not in log:
            raise ValueError(f'missing {marker}')
    if 'unmapped Read32 @ 0x1F' in emulator:
        raise ValueError('unmapped read during capture')
    # Successful fwrite alone did not rule out zero-filled render targets.
    for step in ('boot', 'run'):
        for screen, width in (('top', 400), ('bottom', 320)):
            name = f'shot_{step}_{screen}'
            if f'{name}.bin ok' not in log:
                raise ValueError(f'missing capture {name}')
            with Image.open(folder / f'{name}.png') as image:
                if image.size != (width, 240) or not image.convert('RGB').getbbox():
                    raise ValueError(f'empty or wrong size {name}')
    print('Boot and run have non-black images on both screens. Check audio separately.')


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cia", type=argparse.FileType("rb"))
    parser.add_argument("--capture", type=Path, help="Old Azahar installed CIA idle,run forward output")
    args = parser.parse_args()
    with args.cia as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as cia:
        check(cia)
    if args.capture:
        check_capture(args.capture)
