"""Summarize a completed 3DS autotest log by target and scene."""
import argparse
from collections import defaultdict
from pathlib import Path
import re
from statistics import mean

RECORD = re.compile(r'^(?:\[(\d+)\] )?((?:display|pacing|stats):[^\r\n]*)', re.M)
PACE = re.compile(r'pacing: \[([^\]]+)\] target (30|60) starts (\d+) late (\d+) longest (\d+) vblanks')
RATE = re.compile(r'stats: \[([^\]]+)\] fps (\d+\.\d+) cpu \d+(?:\.\d+)?'
                  r'(?: gpu \d+\.\d+ cmdbuf \d+% skipped \d+ draws \d+ tris \d+'
                  r' uniforms \d+ texbinds \d+ vbo \d+)?')
MEMORY = re.compile(r'stats: \[([^\]]+)\] heap \d+K linfree \d+K vramfree \d+K toons \d+ remote \d+'
                    r' pos -?\d+\.\d+,-?\d+\.\d+,-?\d+\.\d+ h -?\d+')
TARGET = re.compile(r'display: (30|60) fps target')
MOTION = ('idle', 'run forward', 'run + turn right', 'running jump',
          'walk (B)', 'camera orbit (L)', 'reverse')
STREETS = ('travel: Loopy Lane', 'travel: Playground touch',
           'travel: Punchline Place', 'travel: Playground pad')


def paired_windows(log):
    """Pair timings from the same window. Keep startup and mode changes visible."""
    if log.count('autotest: finished') != 1 or log.count('3DS, romfs 00000000') != 1:
        raise ValueError('expected a single completed run')
    pending = target = None
    boundary = ''
    memory_label = None
    for record in RECORD.finditer(log):
        line = record[2]
        setting = TARGET.search(line)
        if setting:
            boundary = 'startup' if target is None else 'switch'
            target = int(setting[1])
        if line.startswith('pacing:'):
            timing = PACE.fullmatch(line)
            if not timing:
                raise ValueError('malformed pacing measurement: ' + line)
            rate, starts, late, longest = map(int, timing.groups()[1:])
            if pending or rate != target or late > starts or (late > 0) != (longest > 60 // rate):
                raise ValueError('inconsistent pacing window')
            pending = (timing[1], rate, starts, late, longest)
            position = record.start()
            timestamp = int(record[1]) if record[1] else None
            memory_label = None
        elif line.startswith('stats:'):
            # The device also logs memory after the FPS line.
            memory = MEMORY.fullmatch(line)
            if memory and memory[1] == memory_label:
                memory_label = None
                continue
            fps = RATE.fullmatch(line)
            if not fps:
                raise ValueError('malformed or unpaired stats: ' + line)
            if not pending or pending[0] != fps[1]:
                raise ValueError('missing pacing measurement for ' + fps[1])
            yield position, timestamp, (*pending, float(fps[2]), boundary)
            memory_label = fps[1]
            pending = None
            boundary = ''
    if pending:
        raise ValueError('unterminated pacing window')


def samples(log):
    for _, _, sample in paired_windows(log):
        yield sample


def check_timing(log, required, *, route=None, minimum=0, offset=0):
    """Check every measured window after boot, including any extra stress steps."""
    if TARGET.findall(log) != ['60']:
        raise ValueError('expected a single 60 fps target with no switches')
    if 'shot: ' in log:
        raise ValueError('repeat with shots off for timing')
    if 'prof: late ' in log.partition('pacing: ')[2]:
        raise ValueError('late frame trace after startup, including the final partial window')
    measured = set()
    count = 0
    times = []
    for position, timestamp, sample in paired_windows(log):
        if route and position >= offset:
            if timestamp is None:
                raise ValueError(f'missing {route} pacing timestamp')
            times.append(timestamp)
        label, _, starts, late, longest, fps, boundary = sample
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
    if route:
        check_windows(log[offset:], times, minimum, route)
    return count


def check_motion(log):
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
    expected = []
    for zone in (2520, 2000, 2520, 2000):
        expected.extend([f'transition: door out start -> zone {zone}', f'load: cover zone {zone}',
                         f'transition: door in complete in zone {zone}'])
    actual = re.findall(r'(?:transition: \w+ (?:out start ->|in complete in)|load: cover) zone \d+', log)
    if actual != expected:
        raise ValueError('incomplete, extra or out-of-order crossings')
    required = ['ttc_hq: ' + steps[i] for i in (0, 2, 4, 5, 7, 9)]
    return check_timing(log, required, route='HQ', minimum=37)


def check_windows(log, times, minimum, route):
    # At one full second the main loop reports again before completing the test.
    start = re.search(r'^\[(\d+)\] autotest: step ', log, re.M)
    end = re.search(r'^\[(\d+)\] autotest: finished', log, re.M)
    if (len(times) < minimum or not start or not end or not 0 <= times[0] - int(start[1]) < 1500
            or not 0 <= int(end[1]) - times[-1] < 1000
            or any(not 800 < b - a < 1800 for a, b in zip(times, times[1:]))):
        raise ValueError(f'missing or interrupted {route} timing data')


def check_streets(log):
    """Require both live journeys, including arrival and both return controls."""
    for error in ('PANIC:', 'load: failed', 'cannot approach', 'autotest: TIMEOUT', 'assets: batch failed',
                  'net: PARSE', 'net: ejected', 'reconnect wait'):
        if error in log:
            raise ValueError(error)
    steps = list(re.finditer(r"autotest: step (\d+) 'travel: ([^']+)'", log))
    expected = ['map', 'approach linktunnel_tt_2226_DNARoot_origin', 'Loopy Lane', 'Playground touch',
                'approach linktunnel_tt_2301_DNARoot_origin', 'Punchline Place', 'focus map',
                'focus Playground', 'Playground pad']
    if ([s[2] for s in steps] != expected
            or any(int(a[1]) >= int(b[1]) for a, b in zip(steps, steps[1:]))):
        raise ValueError('expected both street routes in order')

    # A tunnel can start during the approach. Bound each crossing by its
    # controls so a later arrival cannot stand in for a missing one.
    end = log.index('autotest: finished')
    for cell, approach, back, stop in ((2226, 1, 3, steps[4].start()), (2301, 4, 8, end)):
        outbound = log[steps[approach].end():steps[back].start()]
        inbound = log[steps[back].end():stop]
        if not re.search(rf'net: now in zone {cell}\b.*?transition: tunnel in complete in zone {cell}\b',
                         outbound, re.S):
            raise ValueError(f'missing tunnel arrival in {cell}')
        pad = r'padnav: tab_map activate 100\b.*?' if cell == 2301 else ''
        if not re.search(pad + rf'map: playground from {cell} -> 2000\b.*?net: now in zone 2000\b'
                         r'.*?transition: teleport in complete in zone 2000\b', inbound, re.S):
            raise ValueError(f'missing playground return from {cell}')
    # The selected steps total 42.5 seconds, with partial windows at both ends.
    offset = log.rfind('\n', 0, steps[0].start()) + 1
    return check_timing(log, STREETS, route='street', minimum=41, offset=offset)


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
