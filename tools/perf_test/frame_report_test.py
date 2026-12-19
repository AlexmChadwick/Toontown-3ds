from pathlib import Path
import re
import runpy
import unittest

module = runpy.run_path(str(Path(__file__).with_name('frame_report.py')))
samples = module['samples']
check_motion = module['check_motion']
log = """boot: Old 3DS, romfs 00000000
display: 30 fps target
pacing: [idle] target 30 starts 30 late 1 longest 80 vblanks
stats: [idle] fps 29.8 cpu 5
display: 60 fps target (saved)
pacing: [idle] target 60 starts 6 late 0 longest 1 vblanks
stats: [idle] fps 34.1 cpu 5
pacing: [stride: run] target 60 starts 59 late 1 longest 2 vblanks
stats: [stride: run] fps 58.8 cpu 6
autotest: finished
"""
assert list(samples(log)) == [
    ('idle', 30, 30, 1, 80, 29.8, 'startup'),
    ('idle', 60, 6, 0, 1, 34.1, 'switch'),
    ('stride: run', 60, 59, 1, 2, 58.8, ''),
]
for bad in (log * 2, log.replace('finished', 'interrupted'), log.replace('stats: [stride', 'stats: [walk'),
            log.replace('58.8', 'bad'), log.replace('late 0', 'late 7'), log.replace('target 60', 'target 30'),
            log.replace('longest 2', 'longest 1')):
    try:
        list(samples(bad))
    except ValueError:
        continue
    raise AssertionError('accepted inconsistent frame data')
print('Frame pacing report passed startup, switch, late and invalid window cases')


def window(label, counts='starts 60 late 0 longest 1'):
    return (f'pacing: [{label}] target 60 {counts} vblanks\n'
            f'stats: [{label}] fps 59.8 cpu 5\n')


startup = ('boot: Old 3DS, romfs 00000000\ndisplay: 60 fps target\n' +
           window('idle', 'starts 58 late 1 longest 71'))
finish = 'autotest: finished\n'
motion = startup + ''.join(window(step) for step in module['MOTION']) + finish
assert check_motion(motion) == 420
for bad in (log, motion + motion, motion.replace(finish, ''), motion.replace(window('idle'), ''),
            motion.replace(window('reverse'), ''), motion.replace('60 late 0 longest 1', '0 late 0 longest 0'),
            motion.replace(finish, 'shot: path ok\n' + finish),
            motion.replace(finish, window('stress 64 toons', 'starts 59 late 1 longest 2') + finish)):
    try:
        check_motion(bad)
    except ValueError:
        continue
    raise AssertionError('classified a late or incomplete run as on time')
print('60 fps motion check passed coverage, late, screenshot and incomplete run cases')

check_streets = module['check_streets']
streets = startup
route = [('map', .5), ('approach linktunnel_tt_2226_DNARoot_origin', 1.5), ('Loopy Lane', 10),
         ('Playground touch', 9), ('approach linktunnel_tt_2301_DNARoot_origin', 1.5),
         ('Punchline Place', 10), ('focus map', .5), ('focus Playground', .5), ('Playground pad', 9)]
clock = 0
next_sample = 1000
records = []
for i, (name, seconds) in enumerate(route):
    label = 'travel: ' + name
    records.append(f"[{clock}] autotest: step {i} '{label}'\n")
    streets += records[-1]
    cell = 2226 if i < 4 else 2301
    if name in ('Loopy Lane', 'Punchline Place'):
        streets += f'net: now in zone {cell}\ntransition: tunnel in complete in zone {cell}\n'
    if name.startswith('Playground'):
        if name == 'Playground pad':
            streets += 'padnav: tab_map activate 100\n'
        streets += (f'map: playground from {cell} -> 2000\nnet: now in zone 2000\n'
                    'transition: teleport in complete in zone 2000\n')
    clock += int(1000 * seconds)
    while next_sample <= clock:
        streets += f'[{next_sample}] ' + window(label)
        next_sample += 1000
streets += f'[{clock}] ' + finish
assert check_streets(streets) == 42 * 60
assert check_streets(motion.replace(finish, streets[len(startup):])) == 49 * 60
for bad in (motion, streets.replace('2226', '2301'), streets.replace('padnav:', 'missing:'),
            'autotest: TIMEOUT\n' + streets,
            streets.replace('net: now in zone 2226', 'net: now in zone 22260'),
            streets.replace('zone 2000', 'zone 20000'),
            streets.replace('focus map', 'TEMP').replace('focus Playground', 'focus map').replace('TEMP', 'focus Playground'),
            streets.replace('step 7 ', 'step 6 '),
            *(streets.replace(record, '') for record in records),
            *(re.sub(rf'\[{t}\] pacing: [^\n]+\nstats: [^\n]+\n', '', streets)
              for t in range(1000, clock + 1, 1000)),
            streets.replace('net: now in zone 2000', 'reconnect wait', 1),
            streets.replace('transition: teleport in complete in zone 2000', '', 1),
            streets.replace(window('travel: Playground pad'), ''),
            streets.replace(" 'travel: Playground touch'", ''),
            streets.replace('-> 2000', '-> 3000'), 'PANIC:\n' + streets,
            streets.replace(finish, 'shot: path ok\n' + finish),
            streets.replace('starts 60 late 0 longest 1', 'starts 58 late 2 longest 2', 1)):
    try:
        check_streets(bad)
    except ValueError:
        continue
    raise AssertionError('accepted a late, disconnected or incomplete street test')
print('60 fps street check passed timing, coverage, controls and live return cases')

check_hq = module['check_hq']
hq = startup.split('pacing:')[0]
clock = 0
for visit, (door, opposite) in enumerate((('front', 'back'), ('back', 'front'))):
    for i, (step, seconds) in enumerate((
            (f'approach sz20:toon_landmark_hqTT_DNARoot/door_{visit}', 4),
            ('enter ' + door, 1), ('inside ' + door, 7),
            ('approach door_origin_' + str(1 - visit), 0), ('outside ' + opposite, 7))):
        label = 'ttc_hq: ' + step
        hq += f"[{clock}] autotest: step {visit*5+i} '{label}'\n"
        if i in (2, 4):
            zone = 2520 if i == 2 else 2000
            hq += (f'transition: door out start -> zone {zone}\nload: cover zone {zone}\n'
                   f'transition: door in complete in zone {zone}\n')
        for _ in range(seconds):
            clock += 1000
            hq += f'[{clock}] ' + window(label)
hq += f'[{clock+400}] ' + finish
assert check_hq(hq) == 37 * 60
for bad in (hq.replace('zone 2520', 'zone 2000', 1), hq.replace('enter back', 'enter front'),
            hq.replace('60 late 0', '30 late 0'), hq.replace('59.8', '35.0'),
            hq.replace(finish, 'prof: late 2 vblanks\n' + finish),
            hq.replace('transition: door in complete in zone 2000', ''),
            hq.replace('autotest: finished', 'PANIC: failed\n' + finish),
            *(re.sub(rf'\[{t}\] pacing: [^\n]+\nstats: [^\n]+\n', '', hq)
              for t in range(1000, clock + 1, 1000))):
    try:
        check_hq(bad)
    except ValueError:
        continue
    raise AssertionError('accepted a late or incomplete HQ test')
print('Central HQ check passed route, both exits, partial window and missing counter cases')


class StreetTimingTest(unittest.TestCase):
    def test_drifting_cadence(self):
        for interval in (1008, 1010, 1011):
            with self.subTest(interval=interval):
                full = re.sub(r'\[(\d+)\] pacing:', lambda m: f'[{int(m[1]) * interval // 1000}] pacing:',
                              streets).replace('59.8', f'{60000 / interval:.1f}')
                self.assertEqual(check_streets(full), 2520)
                last = f'[{42 * interval}] ' + window('travel: Playground pad')
                last = last.replace('59.8', f'{60000 / interval:.1f}')
                with self.assertRaises(ValueError):
                    check_streets(full.replace(last, ''))

    def test_final_partial_second(self):
        # A slower cadence can legitimately fit only 41 complete windows.
        full = streets.replace('[42000] ' + window('travel: Playground pad'), '')
        full = re.sub(r'\[(\d+)\] pacing:', lambda m: f'[{int(m[1]) * 1013 // 1000}] pacing:', full)
        full = full.replace('59.8', '59.2').replace('[42500]', '[42532]')
        self.assertEqual(check_streets(full), 2460)
        with self.assertRaises(ValueError):
            check_streets(full.replace('[42532]', '[42533]'))

    def test_incomplete_middle_window(self):
        pair = '[21000] ' + window('travel: Playground touch')
        pace, stats = pair.splitlines(keepends=True)
        for bad in (pace.split('starts')[0] + 'starts\n', pace, stats,
                    pace.replace('starts 60', 'starts bad') + stats,
                    pace + stats.replace('59.8', 'bad'), pace + stats + stats,
                    pair + '[21001] pacing: broken\n', pair + '[21001] stats: broken\n'):
            with self.subTest(record=bad), self.assertRaises(ValueError):
                check_streets(streets.replace(pair, bad))

    def test_device_stats(self):
        label = 'travel: Playground touch'
        pair = window(label)
        heap = f'[21001] stats: [{label}] heap 12K linfree 34K vramfree 56K toons 0 remote 0 pos 0.0,0.0,0.0 h 0\n'
        counters = 'cpu 5.00 gpu 2.10 cmdbuf 12% skipped 0 draws 88 tris 12500 uniforms 23 texbinds 12 vbo 34'
        device = pair.replace('stats:', '[21000] stats:').replace('cpu 5', counters) + heap
        self.assertEqual(check_streets(streets.replace('[21000] ' + pair, '[21000] ' + device)), 2520)


if __name__ == '__main__':
    unittest.main()
