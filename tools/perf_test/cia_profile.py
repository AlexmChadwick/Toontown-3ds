"""Check the built, unencrypted makerom CIA, not just its RSF inputs."""
import argparse
import mmap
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
    if b"dsp::DSP" not in services:
        raise ValueError("DSP service missing")
    caps = struct.unpack_from("<28I", cia, ex + 0x370)
    if (0xff81ff00, 0xff81ff80) not in zip(caps, caps[1:]):
        raise ValueError("missing DSP read/write mapping")
    print("CIA: 268 MHz, no L2, Legacy, 64 MB, dsp::DSP, RW 1ff00000..1ff7ffff")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cia", type=argparse.FileType("rb"))
    with parser.parse_args().cia as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as cia:
        check(cia)
