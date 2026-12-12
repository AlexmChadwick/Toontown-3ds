"""Summarize TTC or four_cogs.py logs with the checkout SHA on line 1."""
import argparse
from pathlib import Path
import re
from statistics import mean


def report(path):
    sha, _, log = path.read_text().partition('\n')
    if not re.fullmatch('[0-9a-f]{40}', sha) or log.count('boot: Old 3DS') != 1:
        raise ValueError(f'{path}: expected one SHA-prefixed Old boot')
    step = re.search(r'\[(\d+)\] autotest: step', log)
    if not step or log.count('autotest: finished') != 1 or 'shot: ' in log[step.start():]:
        raise ValueError(f'{path}: incomplete script or capture enabled')
    boot = int(re.search(r'\[(\d+)\] boot: heaps', log)[1])
    print(sha, 'boot to step ms', int(step[1]) - boot)
    groups = {'idle': 'idle',
              'motion': r'run forward|run \+ turn right|running jump|walk \(B\)|camera orbit \(L\)',
              'views': r'view: ttc_\w+'}
    if '[battle: sound]' in log:
        if '(4 cogs, 1 toons)' not in log or 'net: PARSE' in log or 'net: EJECT' in log:
            raise ValueError(f'{path}: expected a four-Cog battle')
        states = re.findall(r'battle: state (\w+) \(active 1\)', log)
        log = log.partition('battle: state WaitForInput (active 1)')[2]
        if states == ['WaitForInput'] and 'battle: left' not in log and 'battle: movie:' not in log:
            groups = {'input': 'battle: sound'}
        else:
            expected = ['WaitForInput', 'PlayMovie'] * 2 + ['Reward', 'Resume']
            if (states != expected or log.count('battle: left ') != 1 or ' (sad)' in log
                    or log.count(': movieDone') != 2 or log.count(': rewardDone') != 1
                    or log.count('requestAttack track 3 level 1 target -1') != 2
                    or re.findall(r'battle: movie: \d+ effects, (\d+) steps', log) != ['5', '1']
                    or 'has no actor' in log):
                raise ValueError(f'{path}: expected two complete scripted rounds')
            # Keep the return camera cut separate from active combat. The first
            # post-exit fps window can straddle Resume, so count only hitch events.
            log, _, tail = log.partition('battle: left ')
            tail = tail.partition('autotest: finished')[0]
            if 'stats: [fight: rounds] fps ' not in tail:
                raise ValueError(f'{path}: missing return-to-play samples')
            resume = [float(ms) for ms in re.findall(r'prof: \[fight: rounds\] hitch total ([\d.]+)', tail)]
            print(f'after exit: hitches={len(resume)} over100={sum(ms > 100 for ms in resume)} '
                  f'first={resume[0] if resume else None} max={max(resume, default=None)}')
            groups = {'two rounds': r'battle: sound|battle: drop|fight: rounds'}
    for name, labels in groups.items():
        rows = re.findall(r'(?:stats|prof): \[(?:' + labels + r')\] (.*)', log)
        fps = [float(row.split()[1]) for row in rows if row.startswith('fps ')]
        hitches = [float(row.split()[2]) for row in rows if row.startswith('hitch total ')]
        memory = [tuple(map(int, m.groups())) for row in rows
                  if (m := re.match(r'heap (\d+)K linfree (\d+)K vramfree (\d+)K', row))]
        if not fps or len(fps) != len(memory):
            raise ValueError(f'{path}: missing or unpaired {name} samples')
        heap, linear, vram = zip(*memory)
        print(f'{name}: n={len(fps)} fps={min(fps):.1f}/{mean(fps):.2f}/{max(fps):.1f} '
              f'mean reciprocal ms={mean(1000 / rate for rate in fps):.2f} '
              f'hitches={len(hitches)} over100={sum(ms > 100 for ms in hitches)} '
              f'max={max(hitches, default=None)} KiB heap/free linear/free VRAM='
              f'{max(heap)}/{min(linear)}/{min(vram)}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('logs', type=Path, nargs='+')
    for log in parser.parse_args().logs:
        report(log)
