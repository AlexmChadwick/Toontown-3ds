from pathlib import Path
import re
import runpy
import unittest

module = runpy.run_path(str(Path(__file__).with_name('frame_report.py')))
samples = module['samples']
check_motion = module['check_motion']
check_streets = module['check_streets']
check_hq = module['check_hq']
boot = '[0] boot: Old 3DS, romfs 00000000\n[0] display: 60 fps target\n'


def window(t, number, label, *, target=60, starts=60, late=0, longest=1, elapsed=1000):
    stats = f'[{t}] stats: [{label}] '
    return (f'[{t}] pacing: [{label}] target {target} starts {starts} late {late} longest {longest}'
            f' vblanks window {number} elapsed {elapsed} ms\n'
            f'{stats}fps {starts * 1000 / elapsed:.1f} cpu 5.00 gpu 2.10 cmdbuf 12% skipped 0 draws 88'
            f' tris 12500 uniforms 23 texbinds 12 vbo 34 window {number}\n'
            f'{stats}heap 12K linfree 34K vramfree 56K toons 0 remote 0 pos -1.0,0.0,0.0 h 0 window {number}\n')


def finish(t, count):
    return f'[{t}] autotest: finished windows {count}\n'


def street_steps():
    route = [('map', .5), ('approach linktunnel_tt_2226_DNARoot_origin', 1.5), ('Loopy Lane', 10),
             ('Playground touch', 9), ('approach linktunnel_tt_2301_DNARoot_origin', 1.5),
             ('Punchline Place', 10), ('focus map', .5), ('focus Playground', .5), ('Playground pad', 9)]
    for i, (name, seconds) in enumerate(route):
        cell = 2226 if i < 4 else 2301
        events = ''
        if name in ('Loopy Lane', 'Punchline Place'):
            events = f'net: now in zone {cell}\ntransition: tunnel in complete in zone {cell}\n'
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
                events = (f'transition: door out start -> zone {zone}\nload: cover zone {zone}\n'
                          f'transition: door in complete in zone {zone}\n')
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
        log += f"[{clock}] autotest: step {i} '{label}'\n" + events
        clock += int(seconds * 1000)
        while tick <= clock:
            number += 1
            log += window(tick, number, '' if empty_final and tick == clock else label, elapsed=interval)
            tick += interval
    return log + finish(clock, number)


routes = [(street_steps, check_streets, 42500), (hq_steps, check_hq, 38400)]
triple = re.compile(r'^\[\d+\] pacing: .*\n.*stats: .*\n.*stats: .*\n', re.M)


class FrameReportTest(unittest.TestCase):
    def rejected(self, check, log, changes):
        for old, new in changes:
            self.assertIn(old, log)
            with self.subTest(old=old, new=new), self.assertRaises(ValueError):
                check(log.replace(old, new, 1))

    def test_switch(self):
        log = (boot.replace('60', '30') + window(1000, 1, 'idle', target=30, starts=30, late=1, longest=80)
               + '[1100] display: 60 fps target (saved)\n' + window(2100, 2, 'idle', starts=6)
               + window(3100, 3, 'stride: run', starts=59, late=1, longest=2) + finish(3200, 3))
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

    def test_motion(self):
        motion = boot + window(1000, 1, 'idle', starts=58, late=1, longest=71)
        motion += ''.join(window(i * 1000, i, label) for i, label in enumerate(module['MOTION'], 2))
        log = motion + finish(8500, 8)
        self.assertEqual(check_motion(log), 420)
        self.rejected(check_motion, log, [(boot, log + boot), (finish(8500, 8), ''),
                      ('starts 60 late 0 longest 1', 'starts 0 late 0 longest 0'),
                      (finish(8500, 8), 'shot: path ok\n' + finish(8500, 8)),
                      (finish(8500, 8), window(9000, 9, 'stress', starts=59, late=1, longest=2) + finish(9500, 9))])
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
            log = log.replace(second, '[1249] prof: late 2 vblanks\n' + late)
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
                              (f'[{end}] autotest: finished', f'[{end}] prof: late 2 vblanks\n'
                               f'[{end}] autotest: finished')])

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
