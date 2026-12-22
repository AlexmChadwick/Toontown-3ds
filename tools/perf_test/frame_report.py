"""Summarize a completed 3DS autotest log by target and scene."""
import argparse
from collections import defaultdict
from pathlib import Path
import re
from statistics import mean

MARKERS = ('pacing:', 'stats:', 'autotest: finished', 'autotest: step ', 'display: ')
RECORD = re.compile(r'\[([0-9]+)\] (.*)')
STEP = re.compile(r"autotest: step \d+ '[^']*'")
PACE = re.compile(r'pacing: \[([^\]]*)\] target (30|60) starts (\d+) late (\d+) longest (\d+)'
                  r' vblanks window (\d+) elapsed (\d+) ms')
RATE = re.compile(r'stats: \[([^\]]*)\] fps (\d+\.\d+) cpu \d+\.\d+'
                  r' gpu \d+\.\d+ cmdbuf \d+% skipped \d+ draws \d+ tris \d+'
                  r' uniforms \d+ texbinds \d+ vbo \d+ window (\d+)')
MEMORY = re.compile(r'stats: \[([^\]]*)\] heap \d+K linfree \d+K vramfree \d+K toons \d+ remote \d+'
                    r' pos -?\d+\.\d+,-?\d+\.\d+,-?\d+\.\d+ h -?\d+ window (\d+)')
FINISH = re.compile(r'autotest: finished windows (\d+)')
TARGET = re.compile(r'display: (30|60) fps target(?: \((?:saved|session only)\))?')
MOTION = ('idle', 'run forward', 'run + turn right', 'running jump',
          'walk (B)', 'camera orbit (L)', 'reverse')
STREETS = ('travel: Loopy Lane', 'travel: Playground touch',
           'travel: Punchline Place', 'travel: Playground pad')


def records(log):
    """Find measurements even when their timestamp prefix is damaged."""
    previous = -1
    position = 0
    for raw in log.splitlines(keepends=True):
        line = raw.rstrip('\r\n')
        if any(marker in line for marker in MARKERS):
            record = RECORD.fullmatch(line)
            if not record or int(record[1]) < previous:
                raise ValueError('invalid or out-of-order timestamp: ' + line)
            previous = int(record[1])
            if not STEP.fullmatch(record[2]):
                yield position, record[2]
        position += len(raw)


def paired_windows(log):
    """Verify the entire run before granting the first window its startup exemption."""
    if log.count('3DS, romfs 00000000') != 1:
        raise ValueError('expected a single boot')
    target = None
    boundary = ''
    windows = []
    finished = False
    rows = records(log)
    for position, line in rows:
        if finished:
            raise ValueError('unexpected record after completion')
        setting = TARGET.fullmatch(line)
        if setting:
            boundary = 'startup' if target is None else 'switch'
            target = int(setting[1])
            continue
        finish = FINISH.fullmatch(line)
        if finish:
            if int(finish[1]) != len(windows):
                raise ValueError('wrong final window count')
            finished = True
            continue
        timing = PACE.fullmatch(line)
        if not timing:
            raise ValueError('malformed or unpaired measurement: ' + line)
        label = timing[1]
        rate, starts, late, longest, number, elapsed = map(int, timing.groups()[1:])
        if number != len(windows) + 1 or elapsed < 1000:
            raise ValueError('missing or invalid pacing window')
        if rate != target or late > starts or (late > 0) != (longest > 60 // rate):
            raise ValueError('inconsistent pacing window')
        fps = RATE.fullmatch(next(rows, (None, ''))[1])
        if not fps or fps[1] != label or int(fps[3]) != number:
            raise ValueError(f'malformed or unpaired FPS for window {number}')
        memory = MEMORY.fullmatch(next(rows, (None, ''))[1])
        if not memory or memory[1] != label or int(memory[2]) != number:
            raise ValueError(f'malformed or unpaired memory for window {number}')
        windows.append((position, elapsed, (label, rate, starts, late, longest, float(fps[2]), boundary)))
        boundary = ''
    if not finished:
        raise ValueError('missing completion with final window count')
    return windows


def samples(log):
    for _, _, sample in paired_windows(log):
        yield sample


def check_timing(log, required, *, route=None, minimum=0, offset=0):
    """Check every measured window after boot, including any extra stress steps."""
    if TARGET.findall(log) != ['60']:
        raise ValueError('expected a single 60 fps target with no switches')
    if 'shot: ' in log:
        raise ValueError('repeat with shots off for timing')
    windows = paired_windows(log)
    if windows and 'prof: late ' in log[windows[0][0]:]:
        raise ValueError('late frame trace after startup, including the final partial window')
    measured = set()
    count = route_windows = 0
    for position, elapsed, sample in windows:
        if route and position >= offset:
            route_windows += 1
        label, _, starts, late, longest, fps, boundary = sample
        if boundary == 'startup':
            continue
        name = label or 'Unlabeled window'
        if late:
            raise ValueError(f'{name} missed {late} of {starts} frame starts, worst gap {longest} VBlanks')
        if not (58 <= starts <= 62 and 58 <= fps <= 62 and longest == 1):
            raise ValueError('outside the 60 fps cadence for ' + name)
        if route and elapsed >= 1800:
            raise ValueError(f'interrupted {route} timing data')
        if label and position >= offset:
            measured.add(label)
        count += starts
    missing = [label for label in required if label not in measured]
    if missing:
        raise ValueError('missing post-startup samples for ' + ', '.join(missing))
    if route_windows < minimum:
        raise ValueError(f'insufficient {route} timing data')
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
    offset = log.index('autotest: step ')
    return check_timing(log, required, route='HQ', minimum=37, offset=offset)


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
    return check_timing(log, STREETS, route='street', minimum=41, offset=steps[0].start())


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
