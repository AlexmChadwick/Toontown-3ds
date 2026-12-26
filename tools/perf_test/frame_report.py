"""Summarize a completed 3DS autotest log by target and scene."""
import argparse
import re
import struct
from collections import defaultdict
from pathlib import Path
from statistics import mean
from typing import NamedTuple

CLOCK = 268111856  # libctru SYSCLOCK_ARM11
BOOT = re.compile(r'boot: (Old|New) 3DS, romfs 00000000')
ROUTE_ERRORS = ('PANIC:', 'load: failed', 'travel: cannot approach', 'cannot approach', 'autotest: TIMEOUT',
                'assets: batch failed', 'net: PARSE', 'net: ejected', 'reconnect wait')
AUDIO_ERRORS = ('audio: ndspInit failed', 'ndspInit failed', 'audio: cannot open', 'not enough linear memory')
RECONNECT = re.compile(r'net: (?:reconnect wait -> |[a-zA-Z ]+ -> reconnect wait$)')
CONTEXT = (*ROUTE_ERRORS, *AUDIO_ERRORS, 'boot: game data ', 'audio: DSP memory mapped', 'autotest: start ', 'stereo:',
           'net: playing as ', 'shot:', 'prof: late')
MARKERS = ('boot: Old 3DS,', 'boot: New 3DS,', 'pacing:', 'stats:', 'autotest: finished',
           'autotest: step', 'display:', 'load: cover zone', 'net: now in zone',
           'map: playground from', 'padnav: tab_map activate', *CONTEXT)
TIMESTAMP = re.compile(r'\[([0-9]+)\] ')
# Only inspect the leading timestamp token. A colon can be damage inside
# brackets, but a message such as net: district owns the rest of its line.
PREFIX = re.compile(r'\s*(?:\[+[^\[\]]*\]+|[^\s\[]+\]+|\[[^\s\]]*|\d+)?[\s\]:]*')
STEP = re.compile(r"autotest: step ([0-9]+) '([^']*)'")
JOIN = re.compile(r'net: in zone ([0-9]+) of district ([0-9]+) with ([0-9]+) toons')
# Leave state changes such as "net: in zone -> idle" alone.
JOIN_PREFIX = re.compile(r'net: in zone\b(?! -> )')
LATE = re.compile(r'prof: late ([0-9]+) vblanks busy ([0-9]+\.[0-9]{2}) ms wait ([0-9]+\.[0-9]{2})'
                  r' largest [a-z]+ ([0-9]+\.[0-9]{2}) next [a-z]+ ([0-9]+\.[0-9]{2})')
TRANSITION = re.compile(r'transition: \w+ (?:out start|in complete)\b')
CROSSING = re.compile(r'(transition: (?:door|tunnel|teleport) (?:out start ->|in complete in)'
                      r'|load: cover|net: now in) zone ([0-9]+)(.*)')
POINT = r'(-?[0-9]+\.[0-9]{2})'
DOOR = re.compile(r' \(doId ([0-9]+), start: ' + POINT + ', ' + POINT + r'\)')
TUNNEL = re.compile(r' \(start: ' + POINT + ', ' + POINT + ', dur: ' + POINT + r'\)')
ARRIVAL = re.compile(r' \(pos: ' + ', '.join([POINT] * 3) + r', h: (-?[0-9]+\.[0-9])\)')
SUFFIX = {'transition: door out start ->': DOOR, 'transition: tunnel out start ->': TUNNEL,
          'transition: door in complete in': ARRIVAL, 'transition: tunnel in complete in': ARRIVAL}
CONTROL = re.compile(r'map: playground from ([0-9]+) -> ([0-9]+)|padnav: tab_map activate ([0-9]+)')
PACE = re.compile(r'pacing: \[([^\]]*)\] target (30|60) starts (\d+) late (\d+) longest (\d+)'
                  r' vblanks window (\d+) elapsed (\d+) ms ticks (\d+)', re.ASCII)
RATE = re.compile(r'stats: \[([^\]]*)\] fps (\d+\.\d) cpu (\d+\.\d{2})'
                  r' gpu (\d+\.\d{2}) cmdbuf (\d+)% skipped (\d+) draws (\d+) tris (\d+)'
                  r' uniforms (\d+) texbinds (\d+) vbo (\d+) window (\d+)', re.ASCII)
MEMORY = re.compile(r'stats: \[([^\]]*)\] heap (\d+)K linfree (\d+)K vramfree (\d+)K toons (\d+) remote (\d+)'
                    r' pos (-?\d+\.\d),(-?\d+\.\d),(-?\d+\.\d) h (-?\d+) window (\d+)', re.ASCII)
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


def check_decimal(field, places):
    # Round-trip through the client's float before applying its printf precision.
    try:
        formatted = f'{float32(float(field)):.{places}f}'
    except OverflowError as exc:
        raise ValueError('float out of range: ' + field) from exc
    if formatted != field:
        raise ValueError('invalid float: ' + field)


def crossing_message(match):
    kind, zone, suffix = match.groups()
    unsigned(zone)
    pattern = SUFFIX.get(kind)
    if pattern:
        detail = pattern.fullmatch(suffix)
        if not detail:
            raise ValueError('invalid crossing details: ' + match[0])
        fields = detail.groups()
        if pattern is DOOR:
            unsigned(fields[0])
            fields = fields[1:]
        if pattern is ARRIVAL:
            check_decimal(fields[-1], 1)
            fields = fields[:-1]
        for field in fields:
            check_decimal(field, 2)
    elif suffix:
        raise ValueError('unexpected crossing details: ' + match[0])
    return f'{kind} zone {zone}'


def records(log):
    previous = -1
    for raw in re.finditer(r'[^\n]+', log):
        line = raw[0].removesuffix('\r')
        prefix = PREFIX.match(line)
        assert prefix is not None  # The prefix may be empty.
        end = prefix.end()
        message = line[end:]
        if (message.startswith(MARKERS) or TRANSITION.match(message) or RECONNECT.match(message)
                or JOIN_PREFIX.match(message)):
            record = TIMESTAMP.fullmatch(line[:end])
            if not record or unsigned(record[1], 64) < previous:
                raise ValueError('invalid or out-of-order timestamp: ' + line)
            previous = int(record[1])
            yield raw.start(), message


class Run(NamedTuple):
    windows: list
    targets: list[int]
    steps: list[tuple[int, int, str]]
    crossings: list[tuple[int, str]]
    events: list[tuple[int, str]]
    diagnostics: list[tuple[int, int, int, int]]
    finish: int

    def check_no_shots(self):
        if any(line.startswith('shot:') for _, line in self.events):
            raise ValueError('repeat with shots off for timing')

    def check_route_errors(self, *, audio=False):
        errors = ROUTE_ERRORS + AUDIO_ERRORS if audio else ROUTE_ERRORS
        for _, line in self.events:
            if line.startswith(errors) or RECONNECT.match(line):
                raise ValueError(line)

    def late_after_startup(self):
        return bool(self.windows) and any(pos > self.windows[0][0] and line.startswith('prof: late ')
                                          for pos, line in self.events)


def paired_windows(log):
    """Verify the entire run before granting the first window its startup exemption."""
    events, diagnostics = [], []
    targets: list[int] = []
    windows: list = []
    steps, crossings = [], []
    boundary = ''
    finished = None
    total_starts = total_late = total_ticks = 0
    rows = records(log)
    first = next(rows, None)
    if not first or not BOOT.fullmatch(first[1]):
        raise ValueError('expected a single boot before the run')
    events.append(first)
    for position, line in rows:
        if finished is not None:
            raise ValueError('unexpected record after completion')
        if line.startswith('prof: late'):
            trace = LATE.fullmatch(line)
            if not trace or unsigned(trace[1]) < 2:
                raise ValueError('malformed late trace: ' + line)
            for field in trace.groups()[1:]:
                check_decimal(field, 2)
        control = CONTROL.fullmatch(line) or JOIN.fullmatch(line)
        if control:
            if control.re is JOIN:
                unsigned(control[3], 31)  # Client logs occupancy with %d.
            for field in control.groups():
                if field is not None:
                    unsigned(field)
        if control or line.startswith(CONTEXT) or RECONNECT.match(line):
            events.append((position, line))
            continue
        setting = TARGET.fullmatch(line)
        if setting:
            boundary = 'switch' if targets else 'startup'
            targets.append(int(setting[1]))
            continue
        step = STEP.fullmatch(line)
        if step:
            steps.append((position, unsigned(step[1], 31), step[2]))
            continue
        crossing = CROSSING.fullmatch(line)
        if crossing:
            event = crossing_message(crossing)
            events.append((position, event))
            crossings.append((position, event))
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
        memory_pos, memory_line = next(rows, (None, ''))
        memory = MEMORY.fullmatch(memory_line)
        if memory_pos is None or not memory or memory[1] != label or unsigned(memory.groups()[-1]) != number:
            raise ValueError(f'malformed or unpaired memory for window {number}')
        _, _, cpu, gpu, usage, skipped, *draw_stats, _ = fps.groups()
        _, heap, linear, vram, toons, remote, x, y, z, heading, _ = memory.groups()
        check_decimal(cpu, 2)
        check_decimal(gpu, 2)
        check_decimal(usage, 0)
        if unsigned(usage) > 100:
            raise ValueError('invalid command buffer percentage')
        for coordinate in (x, y, z):
            check_decimal(coordinate, 1)
        check_decimal(heading, 0)
        # Both heaps can shrink at boot. These are absolute upper bounds in KiB.
        if unsigned(heap) > 24576 or unsigned(linear) > 24576 or unsigned(vram) > 6144:
            raise ValueError('impossible memory sample: ' + memory_line)
        for field in draw_stats:
            unsigned(field)
        diagnostics.append((memory_pos, unsigned(skipped), unsigned(toons, 31), unsigned(remote, 31)))
        total_starts += starts
        total_late += late
        total_ticks += ticks
        windows.append((position, elapsed, (label, rate, starts, late, longest, float(fps[2]), boundary)))
        boundary = ''
    if finished is None:
        raise ValueError('missing completion with final window totals')
    return Run(windows, targets, steps, crossings, events, diagnostics, finished)


def samples(log):
    for _, _, sample in paired_windows(log).windows:
        yield sample


def check_timing(run, required, *, route=None, minimum=0, offset=0):
    """Check every measured window after boot, including any extra stress steps."""
    if run.targets != [60]:
        raise ValueError('expected a single 60 fps target with no switches')
    run.check_no_shots()
    windows = run.windows
    if run.late_after_startup():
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
    return check_timing(paired_windows(log), MOTION)


def check_hq(log):
    """Require a cold Central round trip through both HQ entrances."""
    hq = 'approach sz20:toon_landmark_hqTT_DNARoot/door_'
    steps = (hq + '0', 'enter front', 'inside front', 'approach door_origin_1', 'outside back',
             hq + '1', 'enter back', 'inside back', 'approach door_origin_0', 'outside front')
    run = paired_windows(log)
    run.check_route_errors()
    if ([name for _, _, name in run.steps] != ['ttc_hq: ' + s for s in steps]
            or any(a[1] >= b[1] for a, b in zip(run.steps, run.steps[1:]))):
        raise ValueError('expected only the Central HQ route in order')
    offset = run.steps[0][0]
    crossings = [(pos, line) for pos, line in run.crossings if not line.startswith('net:')]
    if len(crossings) != 12:
        raise ValueError('expected four HQ crossings')
    # A door can start during input and finish during the destination step.
    for i, (approach, destination, zone) in enumerate(((0, 2, 2520), (3, 4, 2000),
                                                       (5, 7, 2520), (8, 9, 2000))):
        start = run.steps[approach][0]
        stop = run.steps[destination + 1][0] if destination + 1 < len(steps) else run.finish
        crossing = crossings[3 * i:3 * i + 3]
        expected = [f'transition: door out start -> zone {zone}', f'load: cover zone {zone}',
                    f'transition: door in complete in zone {zone}']
        if ([event for _, event in crossing] != expected or crossing[0][0] <= start
                or not run.steps[destination][0] < crossing[-1][0] < stop):
            raise ValueError('invalid crossing for ' + steps[destination])
    required = ['ttc_hq: ' + steps[i] for i in (0, 2, 4, 5, 7, 9)]
    return check_timing(run, required, route='HQ', minimum=37, offset=offset)


def require_events(events, start, stop, expected):
    messages = (message for position, message in events if start < position < stop)
    for marker in expected:
        if marker not in messages:
            raise ValueError('missing or out of order: ' + marker)


def check_streets(log):
    """Require both live journeys, including arrival and both return controls."""
    run = paired_windows(log)
    run.check_route_errors()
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
        require_events(run.events, steps[approach][0], steps[back][0],
                       [f'net: now in zone {cell}', f'transition: tunnel in complete in zone {cell}'])
        pad = ['padnav: tab_map activate 100'] if cell == 2301 else []
        require_events(run.events, steps[back][0], stop,
                       [*pad, f'map: playground from {cell} -> 2000', 'net: now in zone 2000',
                        'transition: teleport in complete in zone 2000'])
    # The selected steps total 42.5 seconds, with partial windows at both ends.
    return check_timing(run, STREETS, route='street', minimum=41, offset=steps[0][0])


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
        log = args.log.read_bytes().decode(errors='replace')
        report(log)
        if args.check_60:
            print(f'{check_motion(log)} measured frame starts on time after startup')
        if args.check_streets_60:
            print(f'{check_streets(log)} measured frame starts on time after startup with both returns')
        if args.check_hq_60:
            print(f'{check_hq(log)} measured frame starts on time after startup with both Central HQ returns')
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
