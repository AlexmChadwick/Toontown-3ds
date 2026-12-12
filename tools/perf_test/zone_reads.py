"""Compare staging read sizes for one sweep of both LODs, not a timing trace."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'pipeline'))
import tz


def pages(data, base, h):
    for i in range(h[3]):
        entry = tz.TTM_TEX.unpack_from(data, base + h[13] + i * tz.TTM_TEX.size)
        yield base + entry[6], entry[7]


def measure(data, base, size, geom, tex):
    h = tz.TTM_HEADER.unpack_from(data, base)
    first = base + min(h[15], h[16])
    end = base + max(h[15] + 16 * h[5], h[16] + 2 * h[6])
    assert geom == 16 * h[5] + 2 * h[6] and end <= base + size
    old_end = end
    runs = []
    for offset, n in pages(data, base, h):
        assert base + size <= offset and offset + n <= len(data)
        old_end = max(old_end, offset + n)
        if runs and runs[-1][1] == offset:
            runs[-1] = runs[-1][0], offset + n
        else:
            runs.append((offset, offset + n))
    # Compare the combined reads with the baker's standalone texture order.
    standalone = tz.model_bytes(data, base, size)
    expected = b''.join(standalone[o:o+n] for o, n in pages(standalone, 0, h))
    assert len(expected) == tex and expected == b''.join(data[a:b] for a, b in runs)
    previous = old_end - first
    if previous > 6 * 1024 * 1024:
        previous = geom + tex  # old fallback: separate geometry and texture reads
    return previous, end - first + tex, geom + tex, end - first


def report(path):
    data = path.read_bytes()
    header = tz.HEADER.unpack_from(data)
    if header[:2] != (b'TZ01', 3):
        raise ValueError(f'{path}: expected TZ3')
    rows = []
    for i in range(header[4]):
        pos = header[8] + i * tz.CHUNK_V2_SIZE
        high = tz.CHUNK.unpack_from(data, pos)
        low = tz.LOW.unpack_from(data, pos + tz.CHUNK.size)
        for model in (high[3:7], low[:4]):
            if model[1]:
                rows.append(measure(data, *model))
    old, bounded, payload, scratch = zip(*rows)
    print(f'{path.name}: {len(rows)} meshes, old {sum(old)}, bounded {sum(bounded)}, '
          f'payload {sum(payload)}, max geometry scratch {max(scratch)} bytes')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('zones', nargs='+', type=Path)
    for zone in parser.parse_args().zones:
        report(zone)
