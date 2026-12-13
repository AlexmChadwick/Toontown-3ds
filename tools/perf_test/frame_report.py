"""Summarize a completed 3DS autotest log by target and scene."""
import argparse
from collections import defaultdict
from pathlib import Path
import re
from statistics import mean

PACE = re.compile(r'pacing: \[(.*?)\] target (30|60) starts (\d+) late (\d+) longest (\d+) vblanks')
RATE = re.compile(r'stats: \[(.*?)\] fps (\d+\.\d+) ')
TARGET = re.compile(r'display: (30|60) fps target')


def samples(log):
    """Pair timings from the same window. Keep startup and mode changes visible."""
    if log.count('autotest: finished') != 1 or log.count('3DS, romfs 00000000') != 1:
        raise ValueError('expected a single completed run')
    pending = target = None
    boundary = ''
    for line in log.splitlines():
        setting = TARGET.search(line)
        if setting:
            boundary = 'startup' if target is None else 'switch'
            target = int(setting[1])
        timing = PACE.search(line)
        if timing:
            rate, starts, late, longest = map(int, timing.groups()[1:])
            if pending or rate != target or late > starts or (late > 0) != (longest > 60 // rate):
                raise ValueError('inconsistent pacing window')
            pending = (timing[1], rate, starts, late, longest)
        fps = RATE.search(line)
        if fps:
            if not pending or pending[0] != fps[1]:
                raise ValueError('missing pacing measurement for ' + fps[1])
            yield (*pending, float(fps[2]), boundary)
            pending = None
            boundary = ''
    if pending:
        raise ValueError('unterminated pacing window')


def report(log):
    groups = defaultdict(list)
    for label, target, starts, late, longest, fps, boundary in samples(log):
        groups[target, boundary, label].append((starts, late, longest, fps))
    if not groups:
        raise ValueError('no paired frame measurements')
    print('target  samples   mean    min   starts   late   max VBlanks   step at sample end')
    for (target, boundary, label), rows in groups.items():
        starts, late, longest, fps = zip(*rows)
        prefix = f'[{boundary}] ' if boundary else ''
        print(f'{target:6} {len(rows):8} {mean(fps):6.2f} {min(fps):6.1f} {sum(starts):8} '
              f'{sum(late):6} {max(longest):13}   {prefix}{label}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    args = parser.parse_args()
    try:
        report(args.log.read_text(errors='replace'))
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
