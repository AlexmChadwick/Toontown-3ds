"""Summarize a completed 3DS autotest log by target and scene."""
import argparse
from collections import defaultdict
from itertools import groupby
from pathlib import Path
import re
from statistics import mean

PACE = re.compile(r'pacing: \[(.*?)\] target (30|60) starts (\d+) late (\d+) longest (\d+) vblanks')
RATE = re.compile(r'stats: \[(.*?)\] fps (\d+\.\d+) ')
TARGET = re.compile(r'display: (30|60) fps target')
EVENT = re.compile(r"autotest: step \d+ '([^']+)'|pacing: \[(.*?)\]|stats: \[.*?\] fps |autotest: (finished)")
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
    if 'prof: late ' in log.partition('pacing: ')[2]:
        raise ValueError('late frame trace after startup, including the final partial window')
    measured = set()
    count = 0
    for label, _, starts, late, longest, fps, boundary in samples(log):
        if boundary == 'startup':
            continue
        if late:
            raise ValueError(f'{label} missed {late} of {starts} frame starts, worst gap {longest} VBlanks')
        if not (58 <= starts <= 62 and 58 <= fps <= 62 and longest == 1):
            raise ValueError('outside the 60 fps cadence for ' + label)
        measured.add(label)
        count += starts
    missing = [label for label in required if label not in measured]
    if missing:
        raise ValueError('missing post-startup samples for ' + ', '.join(missing))
    return count


def check_order(log):
    """Tie each window after startup to the step in progress, up to the finish record."""
    active = None
    finished = False
    windows = 0
    for event in EVENT.finditer(log):
        step, label, finish = event.groups()
        if finished:
            raise ValueError('record after the finish: ' + event[0])
        if step:
            active = step
        elif finish:
            finished = True
        elif label is not None:
            windows += 1
            # Startup ends before or after the first step record.
            if label != active and not (windows == 1 and active is None):
                raise ValueError(f'{label} sample recorded during {active}')


def check_motion(log):
    steps = re.findall(r"autotest: step (\d+) '([^']+)'", log)
    if steps != [(str(i), label) for i, label in enumerate(MOTION)]:
        raise ValueError('expected only the seven motion steps in order')
    # A step can span several windows. The first window is exempt from
    # cadence checks, but its label still belongs to the motion route.
    labels = (match[1] for match in PACE.finditer(log))
    if tuple(label for label, _ in groupby(labels)) != MOTION:
        raise ValueError('unexpected or out-of-order motion samples')
    check_order(log)
    return check_timing(log, MOTION)


def check_hq(log):
    """Require a cold Central round trip through both HQ entrances."""
    for error in ('PANIC:', 'load: failed', 'cannot approach', 'autotest: TIMEOUT', 'assets: batch failed',
                  'net: PARSE', 'net: ejected', 'reconnect wait'):
        if error in log:
            raise ValueError(error)
    hq = 'approach sz20:toon_landmark_hqTT_DNARoot/door_'
    steps = (hq + '0', 'enter front', 'inside front', 'approach door_origin_1', 'outside back',
             hq + '1', 'enter back', 'inside back', 'approach door_origin_0', 'outside front')
    if re.findall(r"autotest: step \d+ '([^']+)'", log) != ['ttc_hq: ' + s for s in steps]:
        raise ValueError('expected only the Central HQ route in order')
    check_order(log)
    expected = []
    for zone in (2520, 2000, 2520, 2000):
        expected.extend([f'transition: door out start -> zone {zone}', f'load: cover zone {zone}',
                         f'transition: door in complete in zone {zone}'])
    actual = re.findall(r'(?:transition: \w+ (?:out start ->|in complete in)|load: cover) zone \d+', log)
    if actual != expected:
        raise ValueError('incomplete, extra or out-of-order crossings')
    count = check_timing(log, ['ttc_hq: ' + steps[i] for i in (0, 2, 4, 5, 7, 9)])
    times = [int(t) for t in re.findall(r'^\[(\d+)\] pacing: ', log, re.M)]
    start = re.search(r'^\[(\d+)\] autotest: step ', log, re.M)
    end = re.search(r'^\[(\d+)\] autotest: finished', log, re.M)
    if (len(times) < 37 or not start or not end or not 0 <= times[0] - int(start[1]) < 1500
            or not 0 <= int(end[1]) - times[-1] < 1200
            or any(not 800 < b - a < 1800 for a, b in zip(times, times[1:]))):
        raise ValueError('missing or interrupted HQ timing data')
    return count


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
    parser.add_argument('--check-hq-60', action='store_true',
                        help='require both Central HQ doors from startup and no subsequent late frames')
    args = parser.parse_args()
    try:
        log = args.log.read_text(errors='replace')
        report(log)
        if args.check_60:
            print(f'{check_motion(log)} measured frame starts on time after startup')
        if args.check_streets_60:
            print(f'{check_streets(log)} measured frame starts on time after startup with both returns')
        if args.check_hq_60:
            print(f'{check_hq(log)} measured frame starts on time after startup with both Central HQ returns')
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
