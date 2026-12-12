"""Check an Old Azahar 'only travel:' run, including destinations after the movies."""
import argparse
from pathlib import Path
import re


def check(log):
    if 'boot: Old 3DS' not in log or 'autotest: finished' not in log:
        raise ValueError('incomplete Old run')
    for problem in ('travel: cannot approach', 'load: failed', 'not installed', 'net: PARSE'):
        if problem in log:
            raise ValueError(problem)
    expected = [2226, 2742, 2200, 2742, 2200, 2000, 2301, 2000]
    arrivals = [int(z) for z in re.findall(r'transition: loaded zone (\d+)', log)]
    finished = [int(z) for z in re.findall(r'transition: \w+ in complete in zone (\d+)', log)]
    if arrivals != expected or finished != expected:
        raise ValueError(f'loads {arrivals}, completed arrivals {finished}, expected {expected}')
    maps = re.findall(r'map: playground from (\d+) -> (\d+)', log)
    if maps != [('2200', '2000'), ('2301', '2000')] or 'padnav: tab_map activate 100' not in log:
        raise ValueError(f'wrong Playground actions: {maps}')
    # Local (-1.5, -6) from each baked origin. A swapped index still gets the zone right.
    doors = re.findall(r'door in complete in zone \d+ \(pos: ([\d.-]+), ([\d.-]+),', log)
    endpoints = [(-3.5, -6.98), (-383.5, 94), (-6.5, 66.98), (-386.5, 64)]
    if len(doors) != len(endpoints):
        raise ValueError(f'expected four door movies, saw {doors}')
    for (x, y), (ex, ey) in zip(doors, endpoints):
        if abs(float(x) - ex) > 0.1 or abs(float(y) - ey) > 0.1:
            raise ValueError(f'wrong door endpoint {x}, {y} vs {ex}, {ey}')
    print('Completed zones:', *finished)
    print('Four door endpoints, both Playground actions, no extra zone load')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    check(parser.parse_args().log.read_text())
