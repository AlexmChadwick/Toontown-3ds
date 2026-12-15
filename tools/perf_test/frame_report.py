"""Summarize a completed 3DS autotest log by target and scene."""
import argparse
from collections import defaultdict
from pathlib import Path
import re
from statistics import mean

PACE = re.compile(r'pacing: \[(.*?)\] target (30|60) starts (\d+) late (\d+) longest (\d+) vblanks')
RATE = re.compile(r'stats: \[(.*?)\] fps (\d+\.\d+) ')
TARGET = re.compile(r'display: (30|60) fps target')
MOTION = ('idle', 'run forward', 'run + turn right', 'running jump',
          'walk (B)', 'camera orbit (L)', 'reverse')
STREETS = ('travel: Loopy Lane', 'travel: Playground touch',
           'travel: Punchline Place', 'travel: Playground pad')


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


def check_timing(log, required):
    """Check every measured window after boot, including any extra stress steps."""
    if TARGET.findall(log) != ['60']:
        raise ValueError('expected a single 60 fps target with no switches')
    if 'shot: ' in log:
        raise ValueError('repeat with shots off for timing')
    measured = set()
    count = 0
    for label, _, starts, late, longest, fps, boundary in samples(log):
        if boundary == 'startup':
            continue
        if not starts or not fps or not longest:
            raise ValueError('empty timing window for ' + label)
        if late:
            raise ValueError(f'{label} missed {late} of {starts} frame starts, worst gap {longest} VBlanks')
        measured.add(label)
        count += starts
    missing = [label for label in required if label not in measured]
    if missing:
        raise ValueError('missing post-startup samples for ' + ', '.join(missing))
    return count


def check_motion(log):
    return check_timing(log, MOTION)


def check_streets(log):
    """Require both live journeys, including arrival and both return controls."""
    for error in ('PANIC:', 'load: failed', 'net: PARSE', 'net: ejected', 'reconnect wait'):
        if error in log:
            raise ValueError(error)
    count = check_timing(log, STREETS)
    markers = []
    for cell, control in ((2226, 'touch'), (2301, 'pad')):
        markers.extend((f'net: now in zone {cell}', f'transition: tunnel in complete in zone {cell}',
                        f" 'travel: Playground {control}'"))
        if control == 'pad':
            markers.append('padnav: tab_map activate 100')
        markers.extend((f'map: playground from {cell} -> 2000', 'net: now in zone 2000',
                        'transition: teleport in complete in zone 2000'))
    for marker in [*markers, 'autotest: finished']:
        _, found, log = log.partition(marker)
        if not found:
            raise ValueError('missing or out of order: ' + marker)
    return count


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
    parser.add_argument('--check-60', action='store_true',
                        help='require the full 60 fps motion test and zero late starts after startup')
    parser.add_argument('--check-streets-60', action='store_true',
                        help='require both street round trips and zero late starts after startup')
    args = parser.parse_args()
    try:
        log = args.log.read_text(errors='replace')
        report(log)
        if args.check_60:
            print(f'{check_motion(log)} measured frame starts on time after startup')
        if args.check_streets_60:
            print(f'{check_streets(log)} measured frame starts on time after startup with both returns')
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
