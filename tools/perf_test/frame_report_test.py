from pathlib import Path
import runpy

samples = runpy.run_path(str(Path(__file__).with_name('frame_report.py')))['samples']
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
