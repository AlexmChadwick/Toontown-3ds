import re
import runpy
import unittest
from pathlib import Path

module = runpy.run_path(str(Path(__file__).with_name('frame_report.py')))
samples = module['samples']
check_motion = module['check_motion']
check_streets = module['check_streets']
check_hq = module['check_hq']
CLOCK = 268111856


def ticks(ms):
    return (ms * CLOCK + 999) // 1000


boot = '[0] boot: Old 3DS, romfs 00000000\n[0] display: 60 fps target\n'


late_trace = 'prof: late 2 vblanks busy 18.00 ms wait 15.00 largest dplace 10.00 next place 5.00'


def window(t, number, label, *, target=60, starts=60, late=0, longest=1, elapsed=1000):
    stats = f'[{t}] stats: [{label}] '
    return (f'[{t}] pacing: [{label}] target {target} starts {starts} late {late} longest {longest}'
            f' vblanks window {number} elapsed {elapsed} ms ticks {ticks(elapsed)}\n'
            f'{stats}fps {starts * 1000 / elapsed:.1f} cpu 5.00 gpu 2.10 cmdbuf 12% skipped 0 draws 88'
            f' tris 12500 uniforms 23 texbinds 12 vbo 34 window {number}\n'
            f'{stats}heap 12K linfree 34K vramfree 56K toons 0 remote 0 pos -1.0,0.0,0.0 h 0 window {number}\n')


def finish(t, count, *, starts=None, late=0, duration=None):
    if starts is None:
        starts = count * 60
    if duration is None:
        duration = count * CLOCK
    return f'[{t}] autotest: finished windows {count} starts {starts} late {late} ticks {duration}\n'


def street_steps():
    route = [('map', .5), ('approach linktunnel_tt_2226_DNARoot_origin', 1.5), ('Loopy Lane', 10),
             ('Playground touch', 9), ('approach linktunnel_tt_2301_DNARoot_origin', 1.5),
             ('Punchline Place', 10), ('focus map', .5), ('focus Playground', .5), ('Playground pad', 9)]
    for i, (name, seconds) in enumerate(route):
        cell = 2226 if i < 4 else 2301
        events = ''
        if name in ('Loopy Lane', 'Punchline Place'):
            events = (f'net: now in zone {cell}\n'
                      f'transition: tunnel in complete in zone {cell} (pos: 1.00, -2.00, 0.00, h: 90.0)\n')
        if name.startswith('Playground'):
            if name == 'Playground pad':
                events += 'padnav: tab_map activate 100\n'
            events += (f'map: playground from {cell} -> 2000\nnet: now in zone 2000\n'
                       'transition: teleport in complete in zone 2000\n')
        yield 'travel: ' + name, seconds, events


def hq_steps():
    for visit, (door, opposite) in enumerate((('front', 'back'), ('back', 'front'))):
        for i, (step, seconds) in enumerate((
                (f'approach sz20:toon_landmark_hqTT_DNARoot/door_{visit}', 4),
                ('enter ' + door, 1), ('inside ' + door, 7),
                ('approach door_origin_' + str(1 - visit), 0), ('outside ' + opposite, 7.2))):
            events = ''
            if i in (2, 4):
                zone = 2520 if i == 2 else 2000
                events = (f'transition: door out start -> zone {zone} (doId 123, start: 1.00, -2.00)\n'
                          f'load: cover zone {zone}\n'
                          f'transition: door in complete in zone {zone} (pos: 1.00, -2.00, 0.00, h: 90.0)\n')
            yield 'ttc_hq: ' + step, seconds, events


def capture(steps, *, first=1000, interval=1000, before=(), empty_final=False):
    log = boot
    clock = 0
    number = 0
    for label in before:
        clock += 1000
        number += 1
        log += window(clock, number, label)
    tick = clock + first
    for i, (label, seconds, events) in enumerate(steps()):
        log += f"[{clock}] autotest: step {i} '{label}'\n"
        log += ''.join(f'[{clock}] {event}\n' for event in events.splitlines())
        clock += int(seconds * 1000)
        while tick <= clock:
            number += 1
            log += window(tick, number, '' if empty_final and tick == clock else label, elapsed=interval)
            tick += interval
    duration = len(before) * CLOCK + (number - len(before)) * ticks(interval)
    return log + finish(clock, number, duration=duration)


routes = [(street_steps, check_streets, 42500), (hq_steps, check_hq, 38400)]
triple = re.compile(r'^\[\d+\] pacing: .*\n.*stats: .*\n.*stats: .*\n', re.MULTILINE)


class FrameReportTest(unittest.TestCase):
    def rejected(self, check, log, changes):
        for old, new in changes:
            self.assertIn(old, log)
            with self.subTest(old=old, new=new), self.assertRaises(ValueError):
                check(log.replace(old, new, 1))

    def test_switch(self):
        log = (boot.replace('60', '30') + window(1000, 1, 'idle', target=30, starts=30, late=1, longest=80)
               + '[1100] display: 60 fps target (saved)\n' + window(2100, 2, 'idle', starts=6)
               + window(3100, 3, 'stride: run', starts=59, late=1, longest=2) + finish(3200, 3, starts=95, late=2))
        self.assertEqual(list(samples(log)), [
            ('idle', 30, 30, 1, 80, 30.0, 'startup'),
            ('idle', 60, 6, 0, 1, 6.0, 'switch'),
            ('stride: run', 60, 59, 1, 2, 59.0, ''),
        ])
        self.rejected(lambda s: list(samples(s)), log, [
            ('finished', 'interrupted'), ('stats: [stride', 'stats: [walk'),
            ('59.0', 'bad'), ('late 0', 'late 7'), ('target 60', 'target 30'), ('longest 2', 'longest 1')])
        with self.assertRaises(ValueError):
            check_motion(log)

    def test_validate_before_startup(self):
        log = capture(street_steps, before=['idle'])
        for bad in (log.replace('windows 43', 'windows 42'), log.replace(' windows 43', ''),
                    log.replace('window 2 ', 'window 1 '), log.replace('window 3 ', 'window 4 '),
                    log.replace('window 1 elapsed 1000 ms', ''), log + window(44000, 44, 'idle')):
            with self.assertRaises(ValueError):
                next(samples(bad))

    def test_completion_totals(self):
        for steps, check, end in routes:
            log = capture(steps)
            rows = triple.findall(log)
            n = len(rows)
            # One fewer window still meets the route minimum.
            shortened = log.replace(rows[-1], '').replace(f'windows {n}', f'windows {n - 1}')
            with self.assertRaisesRegex(ValueError, 'totals'):
                check(shortened)
            for changed in (finish(end, n, starts=n * 60 - 1), finish(end, n, late=1),
                            finish(end, n, duration=n * CLOCK + 1)):
                with self.assertRaisesRegex(ValueError, 'totals'):
                    next(samples(log.replace(finish(end, n), changed)))

    def test_elapsed_and_fps(self):
        for steps, check, end in routes:
            log = capture(steps)
            rows = triple.findall(log)
            n = len(rows)
            for ms in (1500, 1799, 1800):
                row = rows[19].replace(f'1000 ms ticks {CLOCK}', f'{ms} ms ticks {ticks(ms)}')
                done = finish(end, n, duration=(n - 1) * CLOCK + ticks(ms))
                bad = log.replace(rows[19], row).replace(finish(end, n), done)
                with self.assertRaisesRegex(ValueError, 'inconsistent FPS'):
                    check(bad)
                corrected = bad.replace(row, row.replace('fps 60.0', f'fps {60000 / ms:.1f}'))
                self.assertEqual(len(list(samples(corrected))), n)
                with self.assertRaisesRegex(ValueError, 'cadence'):
                    check(corrected)

        # Both samples truncate to 1000 ms but straddle the 59.95 rounding boundary.
        for extra, rate in ((200000, '60.0'), (250000, '59.9')):
            row = window(1000, 1, 'idle').replace(str(CLOCK), str(CLOCK + extra)).replace('60.0', rate)
            log = boot + row + finish(1000, 1, duration=CLOCK + extra)
            self.assertEqual(next(samples(log))[5], float(rate))
            self.rejected(lambda s: next(samples(s)), log, [
                ('elapsed 1000', 'elapsed 1001'), ('fps ' + rate, 'fps 60.00'),
                ('starts 60', 'starts 4294967296'), ('draws 88', 'draws 4294967296'),
                ('remote 0', 'remote 2147483648'), ('[1000]', '[18446744073709551616]'),
                ('ticks ' + str(CLOCK + extra), 'ticks 18446744073709551616')])

    def test_late_trace_boundaries(self):
        for steps, check, end in routes:
            log = capture(steps)
            first = triple.findall(log)[0]
            trace = f'[1000] {late_trace}\n'
            # Same timestamp on both sides of the startup window.
            self.assertEqual(check(log.replace(first, trace + first)), check(log))
            for marker in (first, finish(end, end // 1000)):
                extra = first + trace if marker == first else f'[{end}] {late_trace}\n' + marker
                with self.assertRaisesRegex(ValueError, 'late frame trace'):
                    check(log.replace(marker, extra))
            startup = log.replace(first, trace + first)
            self.rejected(check, startup, [
                (trace, late_trace + '\n'), ('[1000] prof:', '[1001] prof:'),
                (late_trace, 'prof: late'), (late_trace, 'prof: late 2 vblanks'),
                ('late 2 vblanks', 'late 4294967296 vblanks'), ('busy 18.00', 'busy 18.0'),
                ('wait 15.00', 'wait NaN'), ('next place 5.00', 'next place 5.00 extra')])

    def test_hq_crossing_order(self):
        log = re.sub(r'^\[[0-9]+\]', '[0]', capture(hq_steps), flags=re.MULTILINE)
        self.assertEqual(check_hq(log), 2220)
        lines = log.splitlines(True)
        for i, line in enumerate(lines):
            if not line.startswith(('[0] transition:', '[0] load:')):
                continue
            for replacement in ([], [line, line], [line.rstrip() + ' extra\n']):
                with self.subTest(index=i, replacement=replacement), self.assertRaises(ValueError):
                    check_hq(''.join(lines[:i] + replacement + lines[i+1:]))
            if 'door out start' in line:
                with self.subTest(index=i), self.assertRaisesRegex(ValueError, 'invalid crossing'):
                    check_hq(''.join(lines[:i] + [lines[i+1], line] + lines[i+2:]))

    def test_memory_limits(self):
        log = capture(hq_steps)
        for field, limit in [('heap 12K', 24576), ('linfree 34K', 24576), ('vramfree 56K', 6144)]:
            key = field.split()[0]
            for value in (0, limit):
                self.assertEqual(check_hq(log.replace(field, f'{key} {value}K')), 2220)
            for bad in ('-1', '1.0', '１２', str(limit + 1), '4294967296'):
                with self.subTest(key=key, bad=bad), self.assertRaises(ValueError):
                    check_hq(log.replace(field, f'{key} {bad}K', 1))
        # Frame totals include actors and UI. Only the zone plan has a 150 draw cap.
        self.assertEqual(check_hq(log.replace('draws 88 tris 12500', 'draws 151 tris 15001')), 2220)

    def test_hq_completion_boundary(self):
        log = capture(hq_steps)
        self.assertEqual(check_hq(log + '[38401] net: in zone -> idle\n[38401] shutdown: complete\n'), 2220)
        lines = log.splitlines(keepends=True)
        start = next(i for i, line in enumerate(lines) if 'autotest: step 9 ' in line)
        for moved in ([start + 3], range(start, start + 4)):
            late = ''.join(line for i, line in enumerate(lines) if i not in moved)
            late += ''.join('[38401] ' + lines[i].split('] ', 1)[1] for i in moved)
            with self.assertRaises(ValueError):
                check_hq(late)
        with self.assertRaises(ValueError):
            check_hq(log + "[38401] autotest: step 10 'idle'\n")

    def test_marker_prefixes(self):
        for steps, check, end in routes:
            log = capture(steps)
            completion = finish(end, end // 1000)
            for marker in ('stats: test', 'pacing:', 'display: 30 fps target', 'autotest: finished',
                           'prof: late 2 vblanks', 'shot: test', 'boot: Old 3DS, romfs 00000000',
                           "autotest: step 1 'idle'", 'transition: door in complete in zone 2000'):
                district = f'[{end}] net: district 1 "{marker}"\n'
                self.assertEqual(check(log.replace(completion, district + completion)), check(log))
            for prefix in ('', '[2025x] ', '[20250 ', '20250] ', '[20250]  ', '[20250]', '[20 250] '):
                with self.subTest(prefix=prefix), self.assertRaises(ValueError):
                    check(log.replace(completion, prefix + 'stats: bad\n' + completion))

    def test_damaged_timestamp(self):
        log = capture(hq_steps)
        for prefix in ('[38401:0]', '[1000]]', '[[1000]]', '[1000]:', '[１０００]', '[1000.0]', '[1000]  '):
            with self.subTest(prefix=prefix):
                with self.assertRaisesRegex(ValueError, 'timestamp'):
                    check_hq(log + f"{prefix} autotest: step 42 'extra'\n")
                with self.assertRaisesRegex(ValueError, 'timestamp'):
                    check_hq(log.replace('[38400] autotest:', prefix + ' stats: bad\n[38400] autotest:'))

    def test_diagnostic_and_crossing_fields(self):
        log = capture(hq_steps)
        huge = '9' * 41
        self.rejected(check_hq, log, [
            ('cmdbuf 12%', 'cmdbuf 101%'), ('cpu 5.00', 'cpu 5.0'), ('gpu 2.10', 'gpu 2.100'),
            ('gpu 2.10', f'gpu {huge}.00'),
            ('pos -1.0', 'pos -1.00'), ('pos -1.0', f'pos {huge}.0'), ('h 0 window', f'h {huge} window'),
            ('load: cover zone 2520', 'load: cover zone 2520.5'), ('zone 2520', 'zone 4294967296'),
            ('doId 123', 'doId 4294967296'), ('start: 1.00', 'start: 1.0'),
            ('h: 90.0)', 'h: 90.0) extra'), (' (doId 123, start: 1.00, -2.00)', '')])
        self.assertEqual(check_hq(log.replace('h 0 window', 'h -0 window')), 2220)

    def test_hq_crossing_intervals(self):
        # Equal timestamps isolate file order from the monotonic clock check.
        lines = re.sub(r'^\[[0-9]+\]', '[0]', capture(hq_steps), flags=re.MULTILINE).splitlines(True)
        events = [line for line in lines if line.startswith(('[0] transition:', '[0] load:'))]
        base = [line for line in lines if line not in events]
        with self.assertRaises(ValueError):
            check_hq(''.join(base[:-1] + events + base[-1:]))
        with self.assertRaises(ValueError):
            check_hq(''.join(lines[1:] + lines[:1]))
        for approach, dest in ((0, 2), (3, 4), (5, 7), (8, 9)):
            first = next(j for j, x in enumerate(lines) if f'step {dest} ' in x) + 1
            rest = lines[:first] + lines[first + 3:]
            begin = next(j for j, x in enumerate(rest) if f'step {approach} ' in x)
            with self.assertRaises(ValueError):
                check_hq(''.join(rest[:first - 1] + lines[first:first + 3] + rest[first - 1:]))
            # Start during input, finish in the destination step.
            self.assertEqual(check_hq(''.join(rest[:begin + 1] + lines[first:first + 2]
                                              + rest[begin + 1:first] + [lines[first + 2]] + rest[first:])), 2220)
            with self.assertRaises(ValueError):
                check_hq(''.join(rest[:begin] + lines[first:first + 3] + rest[begin:]))

    def test_street_route_evidence(self):
        log = capture(street_steps)
        for marker in ('net: now in zone 2226', 'padnav: tab_map activate 100',
                       'map: playground from 2301 -> 2000', 'transition: teleport in complete in zone 2000'):
            line = next(x for x in log.splitlines() if x.endswith(marker))
            self.rejected(check_streets, log, [(marker, f'net: district 1 "{marker}"'),
                                               (line, marker), (marker, marker + '.5')])

    def test_motion(self):
        motion = boot + window(1000, 1, 'idle', starts=58, late=1, longest=71)
        motion += ''.join(window(i * 1000, i, label) for i, label in enumerate(module['MOTION'], 2))
        done = finish(8500, 8, starts=478, late=1)
        log = motion + done
        self.assertEqual(check_motion(log), 420)
        extra = window(9000, 9, 'stress', starts=59, late=1, longest=2)
        self.rejected(check_motion, log, [(boot, log + boot), (done, ''),
                      ('starts 60 late 0 longest 1', 'starts 0 late 0 longest 0'),
                      ('window 2 elapsed 1000', 'window 2 elapsed 4294967296'),
                      ('fps 60.0', 'fps 59.9'), (done, 'shot: path ok\n' + done),
                      (done, extra + finish(9500, 9, starts=537, late=2))])
        for label in ('idle', 'reverse'):
            with self.assertRaises(ValueError):
                check_motion(log.replace(f'[{label}]', '[]'))

    def test_routes(self):
        streets = capture(street_steps, before=['idle'])
        self.assertEqual(check_streets(streets), 2520)
        self.assertEqual(check_streets(capture(street_steps, before=['idle', *module['MOTION']])), 2940)
        self.rejected(check_streets, streets, [
            ('2226', '2301'), ('padnav:', 'missing:'), (boot, 'autotest: TIMEOUT\n' + boot),
            ('net: now in zone 2226', 'net: now in zone 22260'), ('zone 2000', 'zone 20000'),
            ('step 7 ', 'step 6 '), ('net: now in zone 2000', 'reconnect wait'),
            ('transition: teleport in complete in zone 2000', ''), ('-> 2000', '-> 3000'),
            (boot, 'PANIC:\n' + boot), (boot, 'shot: path ok\n' + boot),
            *((line, '') for line in streets.splitlines() if 'autotest: step ' in line)])
        with self.assertRaises(ValueError):
            check_streets(streets.replace('focus map', 'TEMP').replace('focus Playground', 'focus map')
                          .replace('TEMP', 'focus Playground'))
        hq = capture(hq_steps)
        self.assertEqual(check_hq(hq), 2220)
        self.rejected(check_hq, hq, [('zone 2520', 'zone 2000'), ('enter back', 'enter front'),
                      ('transition: door in complete in zone 2000', ''), (boot, 'PANIC:\n' + boot)])

    def test_deletions(self):
        for steps, check, end in routes:
            for interval in (1000, 1008, 1010, 1011, 1012, 1013):
                log = capture(steps, first=interval, interval=interval)
                self.assertEqual(check(log), (end // interval - 1) * 60)
                for row in triple.finditer(log):
                    with self.subTest(interval=interval, row=row.start()), self.assertRaises(ValueError):
                        check(log[:row.start()] + log[row.end():])

    def test_shifted_start(self):
        for steps, check, end in routes:
            log = capture(steps, first=250)
            self.assertEqual(check(log), end // 1000 * 60)
            first, second = triple.findall(log)[:2]
            late = second.replace('60 late 0 longest 1', '59 late 1 longest 2').replace('fps 60.', 'fps 59.')
            log = log.replace(second, f'[1249] {late_trace}\n' + late)
            with self.assertRaises(ValueError):
                check(log)
            with self.assertRaises(ValueError):
                check(log.replace(first, ''))

    def test_completion_and_waiting(self):
        for steps, check, end in routes:
            count = end // 1000 * 60
            self.assertEqual(check(capture(steps, before=[''] * 3)), count + 120)
            log = capture(steps, first=end % 1000 + 1)
            self.assertEqual(check(log.replace(f'[{end}]', f'[{end + 1}]')), count - 60)
            for empty in (True, False):
                log = capture(steps, first=end % 1000, empty_final=empty)
                log = log.replace(f'[{end - 1000}]', f'[{end - 999}]')
                self.assertEqual(check(log), count)
                last = triple.findall(log)[-1]
                self.assertEqual('[]' in last, empty)
                self.rejected(check, log, [(last, ''), (last, last.replace('late 0 longest 1', 'late 1 longest 2')),
                              (last, last.replace('starts 60', 'starts 30')),
                              (f'[{end}] autotest: finished', f'[{end}] {late_trace}\n[{end}] autotest: finished')])

    def test_device_records(self):
        for steps, check, end in routes:
            log = capture(steps, first=250)
            row = triple.findall(log)[20]
            pace, fps, memory = row.splitlines(keepends=True)
            delayed = pace + (fps + memory).replace('[20250]', '[20251]')
            self.assertEqual(check(log.replace(row, delayed).replace('\n', '\r\n')), end // 1000 * 60)
            for bad in (pace, fps, memory, row + pace, row + fps, row + memory,
                        pace + fps + memory.replace('remote 0', 'remote bad'),
                        row.replace('fps 60.0', 'fps 35.0'), row.replace('elapsed 1000', 'elapsed 1800'),
                        row.replace('elapsed 1000', 'elapsed 999'), row.replace('[20250] ', ''),
                        pace.split('starts')[0] + 'starts\n', pace.replace('starts 60', 'starts bad') + fps + memory,
                        pace + fps.replace('60.0', 'bad') + memory, pace + fps + memory.split(' pos')[0] + '\n',
                        pace + fps.replace('20250', '19250') + memory, pace + fps + memory.replace('20250', '19250'),
                        pace + fps.replace('window 21', 'window 20') + memory,
                        pace + fps + memory.replace('window 21', 'window 20'),
                        row + pace.replace('] pacing:', ']  pacing:'), row + '[20251] stats: broken\n',
                        *(row + part.replace('20250', '2025x') for part in (pace, fps, memory)),
                        *(pace + fps.split(cut)[0] + '\n' + memory for cut in (' cpu', ' gpu', ' vbo'))):
                with self.subTest(record=bad), self.assertRaises(ValueError):
                    check(log.replace(row, bad))


if __name__ == '__main__':
    unittest.main()
