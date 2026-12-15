from pathlib import Path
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
