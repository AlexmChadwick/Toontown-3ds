from pathlib import Path
import re
import runpy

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
steps = [f"autotest: step {i} '{label}'\n" for i, label in enumerate(module['MOTION'])]
motion = startup + ''.join(record + window(label) for record, label in zip(steps, module['MOTION'])) + finish
assert check_motion(motion) == 420
assert check_motion(motion.replace(steps[2], window('run forward') + steps[2])) == 480
assert check_motion(motion.replace(finish, window('reverse') * 2 + finish)) == 540
assert check_motion(motion.replace(startup, startup.split('pacing:')[0]).replace(
    steps[0], steps[0] + window('idle', 'starts 58 late 1 longest 71'))) == 420
for bad in (motion.replace(finish, window('stress 64 toons') + finish),
            motion.replace(finish, "autotest: step 75 'stress 64 toons'\n" + finish),
            motion.replace(steps[2], steps[2] * 2),
            motion.replace(steps[2], '').replace(steps[3], steps[3] + steps[2]),
            motion.replace(steps[4], ''),
            motion.replace(steps[1], steps[1].replace('step 1', 'step 2')),
            motion.replace(finish, window('walk (B)') + finish),
            motion.replace('[idle]', '[stress 64 toons]', 2),
            # Every window keeps a passing cadence. Only the order of the records is wrong.
            motion.replace(steps[6] + window('reverse'), window('reverse') * 2 + steps[6]),
            motion.replace(steps[6] + window('reverse'), window('reverse') + steps[6] + window('reverse')),
            motion.replace(window('reverse') + finish, finish + window('reverse')),
            motion.replace(window('reverse') + finish, window('reverse') + finish + window('reverse')),
            motion.replace(steps[2], '').replace(window('run + turn right'), window('run + turn right') + steps[2])):
    try:
        check_motion(bad)
    except ValueError:
        continue
    raise AssertionError('accepted unexpected motion steps or samples at passing cadence')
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
for cell, name, control in ((2226, 'Loopy Lane', 'touch'), (2301, 'Punchline Place', 'pad')):
    streets += (f'net: now in zone {cell}\ntransition: tunnel in complete in zone {cell}\n'
                + window('travel: ' + name) + f"autotest: step 1 'travel: Playground {control}'\n")
    if control == 'pad':
        streets += 'padnav: tab_map activate 100\n'
    streets += (f'map: playground from {cell} -> 2000\nnet: now in zone 2000\n'
                'transition: teleport in complete in zone 2000\n' + window('travel: Playground ' + control))
streets += finish
assert check_streets(streets) == 240
assert check_streets(motion.replace(finish, streets[len(startup):])) == 660
for bad in (motion, streets.replace('2226', '2301'), streets.replace('padnav:', 'missing:'),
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
            re.sub(r"(\[\d+\] autotest: step 9 [^\n]+\n)(.*?)(?=\[\d+\] autotest: finished)", r'\2\1', hq, flags=re.S),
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
