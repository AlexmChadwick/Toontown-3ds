"""Summarize a completed 3DS autotest log by target and scene."""
import argparse
from collections import defaultdict
from pathlib import Path
import re
from statistics import mean
import struct
from typing import NamedTuple

CLOCK = 268111856  # libctru SYSCLOCK_ARM11
MARKERS = ('pacing:', 'stats:', 'autotest: finished', 'autotest: step', 'display:')
RECORD = re.compile(r'\[([0-9]+)\] (.*)')
# Recognize a damaged timestamp only at the start, before the message kind.
CANDIDATE = re.compile(r'\s*(?:\[[^\]:]*\]|[^:\s]*\]|\[[^:\s]*|[0-9]+)?\s*')
STEP = re.compile(r"autotest: step ([0-9]+) '([^']*)'")
CROSSING = re.compile(r'(?:transition: \w+ (?:out start ->|in complete in)|load: cover) zone [0-9]+\b')
PACE = re.compile(r'pacing: \[([^\]]*)\] target (30|60) starts (\d+) late (\d+) longest (\d+)'
                  r' vblanks window (\d+) elapsed (\d+) ms ticks (\d+)', re.ASCII)
RATE = re.compile(r'stats: \[([^\]]*)\] fps (\d+\.\d) cpu \d+\.\d+'
                  r' gpu \d+\.\d+ cmdbuf (\d+)% skipped (\d+) draws (\d+) tris (\d+)'
                  r' uniforms (\d+) texbinds (\d+) vbo (\d+) window (\d+)', re.ASCII)
MEMORY = re.compile(r'stats: \[([^\]]*)\] heap (\d+)K linfree (\d+)K vramfree (\d+)K toons (\d+) remote (\d+)'
                    r' pos -?\d+\.\d+,-?\d+\.\d+,-?\d+\.\d+ h -?\d+ window (\d+)', re.ASCII)
FINISH = re.compile(r'autotest: finished windows (\d+) starts (\d+) late (\d+) ticks (\d+)', re.ASCII)
TARGET = re.compile(r'display: (30|60) fps target(?: \((?:saved|session only)\))?')
MOTION = ('idle', 'run forward', 'run + turn right', 'running jump',
          'walk (B)', 'camera orbit (L)', 'reverse')
STREETS = ('travel: Loopy Lane', 'travel: Playground touch',
           'travel: Punchline Place', 'travel: Playground pad')


def unsigned(field, bits=32):
    value = int(field)
    if not 0 <= value < 1 << bits:
        raise ValueError(f'field outside uint{bits}: {field}')
    return value


def float32(value):
    return struct.unpack('f', struct.pack('f', value))[0]


def records(log):
    previous = -1
    position = 0
    for raw in log.splitlines(keepends=True):
        line = raw.rstrip('\r\n')
        record = RECORD.fullmatch(line)
        message = record[2] if record else line[CANDIDATE.match(line).end():]
        if message.lstrip().startswith(MARKERS) or CROSSING.match(message.lstrip()):
            if not record or message != message.lstrip() or unsigned(record[1], 64) < previous:
                raise ValueError('invalid or out-of-order timestamp: ' + line)
            previous = int(record[1])
            yield position, message
        position += len(raw)


class Run(NamedTuple):
    windows: list
    targets: list[int]
    steps: list[tuple[int, int, str]]
    crossings: list[tuple[int, str]]
    finish: int


def paired_windows(log):
    """Verify the entire run before granting the first window its startup exemption."""
    if len(re.findall(r'^(?:\[[0-9]+\] )?boot: (?:Old|New) 3DS, romfs 00000000\b', log, re.M)) != 1:
        raise ValueError('expected a single boot')
    targets, steps, crossings, windows = [], [], [], []
    boundary = ''
    finished = None
    total_starts = total_late = total_ticks = 0
    rows = records(log)
    for position, line in rows:
        if finished is not None:
            raise ValueError('unexpected record after completion')
        setting = TARGET.fullmatch(line)
        if setting:
            boundary = 'switch' if targets else 'startup'
            targets.append(int(setting[1]))
            continue
        step = STEP.fullmatch(line)
        if step:
            steps.append((position, unsigned(step[1], 31), step[2]))
            continue
        crossing = CROSSING.match(line)
        if crossing:
            crossings.append((position, crossing[0]))
            continue
        finish = FINISH.fullmatch(line)
        if finish:
            totals = tuple(unsigned(field, 64) for field in finish.groups()[1:])
            if unsigned(finish[1]) != len(windows) or totals != (total_starts, total_late, total_ticks):
                raise ValueError('wrong final window count or totals')
            finished = position
            continue
        timing = PACE.fullmatch(line)
        if not timing:
            raise ValueError('malformed or unpaired measurement: ' + line)
        label = timing[1]
        rate, starts, late, longest, number, elapsed = map(unsigned, timing.groups()[1:-1])
        ticks = unsigned(timing[8], 64)
        if number != len(windows) + 1 or elapsed < 1000 or ticks * 1000 // CLOCK != elapsed:
            raise ValueError('missing or invalid pacing window')
        if not targets or rate != targets[-1] or late > starts or (late > 0) != (longest > 60 // rate):
            raise ValueError('inconsistent pacing window')
        fps = RATE.fullmatch(next(rows, (None, ''))[1])
        if not fps or fps[1] != label or unsigned(fps.groups()[-1]) != number:
            raise ValueError(f'malformed or unpaired FPS for window {number}')
        # Match the client's single-precision product, division and %.1f output.
        expected = float32(float32(float32(starts) * float32(CLOCK)) / float32(ticks))
        if fps[2] != f'{expected:.1f}':
            raise ValueError(f'inconsistent FPS for window {number}')
        memory = MEMORY.fullmatch(next(rows, (None, ''))[1])
        if not memory or memory[1] != label or unsigned(memory.groups()[-1]) != number:
            raise ValueError(f'malformed or unpaired memory for window {number}')
        for field in fps.groups()[2:-1] + memory.groups()[1:4]:
            unsigned(field)
        for field in memory.groups()[4:6]:
            unsigned(field, 31)
        total_starts += starts
        total_late += late
        total_ticks += ticks
        windows.append((position, elapsed, (label, rate, starts, late, longest, float(fps[2]), boundary)))
        boundary = ''
    if finished is None:
        raise ValueError('missing completion with final window totals')
    return Run(windows, targets, steps, crossings, finished)


def samples(log):
    for _, _, sample in paired_windows(log).windows:
        yield sample


def check_timing(log, run, required, *, route=None, minimum=0, offset=0):
    """Check every measured window after boot, including any extra stress steps."""
    if run.targets != [60]:
        raise ValueError('expected a single 60 fps target with no switches')
    if re.search(r'^(?:\[[0-9]+\] )?shot: ', log, re.M):
        raise ValueError('repeat with shots off for timing')
    windows = run.windows
    if windows and re.search(r'^(?:\[[0-9]+\] )?prof: late ', log[windows[0][0]:], re.M):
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
    return check_timing(log, paired_windows(log), MOTION)


def check_hq(log):
    """Require a cold Central round trip through both HQ entrances."""
    for error in ('PANIC:', 'load: failed', 'cannot approach', 'autotest: TIMEOUT', 'assets: batch failed',
                  'net: PARSE', 'net: ejected', 'reconnect wait'):
        if error in log:
            raise ValueError(error)
    hq = 'approach sz20:toon_landmark_hqTT_DNARoot/door_'
    steps = (hq + '0', 'enter front', 'inside front', 'approach door_origin_1', 'outside back',
             hq + '1', 'enter back', 'inside back', 'approach door_origin_0', 'outside front')
    run = paired_windows(log)
    if ([name for _, _, name in run.steps] != ['ttc_hq: ' + s for s in steps]
            or any(a[1] >= b[1] for a, b in zip(run.steps, run.steps[1:]))):
        raise ValueError('expected only the Central HQ route in order')
    offset = run.steps[0][0]
    expected = []
    for zone in (2520, 2000, 2520, 2000):
        expected.extend([f'transition: door out start -> zone {zone}', f'load: cover zone {zone}',
                         f'transition: door in complete in zone {zone}'])
    actual = [event for _, event in run.crossings]
    if actual != expected or not (offset < run.crossings[0][0] < run.crossings[-1][0] < run.finish):
        raise ValueError('incomplete, extra or out-of-order crossings')
    required = ['ttc_hq: ' + steps[i] for i in (0, 2, 4, 5, 7, 9)]
    return check_timing(log, run, required, route='HQ', minimum=37, offset=offset)


def check_streets(log):
    """Require both live journeys, including arrival and both return controls."""
    for error in ('PANIC:', 'load: failed', 'cannot approach', 'autotest: TIMEOUT', 'assets: batch failed',
                  'net: PARSE', 'net: ejected', 'reconnect wait'):
        if error in log:
            raise ValueError(error)
    run = paired_windows(log)
    steps = [step for step in run.steps if step[2].startswith('travel: ')]
    expected = ['map', 'approach linktunnel_tt_2226_DNARoot_origin', 'Loopy Lane', 'Playground touch',
                'approach linktunnel_tt_2301_DNARoot_origin', 'Punchline Place', 'focus map',
                'focus Playground', 'Playground pad']
    if ([s[2] for s in steps] != ['travel: ' + name for name in expected]
            or any(a[1] >= b[1] for a, b in zip(steps, steps[1:]))):
        raise ValueError('expected both street routes in order')

    # A tunnel can start during the approach. Bound each crossing by its
    # controls so a later arrival cannot stand in for a missing one.
    for cell, approach, back, stop in ((2226, 1, 3, steps[4][0]), (2301, 4, 8, run.finish)):
        outbound = log[steps[approach][0]:steps[back][0]]
        inbound = log[steps[back][0]:stop]
        if not re.search(rf'net: now in zone {cell}\b.*?transition: tunnel in complete in zone {cell}\b',
                         outbound, re.S):
            raise ValueError(f'missing tunnel arrival in {cell}')
        pad = r'padnav: tab_map activate 100\b.*?' if cell == 2301 else ''
        if not re.search(pad + rf'map: playground from {cell} -> 2000\b.*?net: now in zone 2000\b'
                         r'.*?transition: teleport in complete in zone 2000\b', inbound, re.S):
            raise ValueError(f'missing playground return from {cell}')
    # The selected steps total 42.5 seconds, with partial windows at both ends.
    return check_timing(log, run, STREETS, route='street', minimum=41, offset=steps[0][0])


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
