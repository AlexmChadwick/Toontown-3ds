"""Memory drift check for an Old Azahar soak: autotest 'repeat N' with an 'only' selection.

Prints the last heap / linear free / VRAM free (KiB) of every step in every pass, and exits 1
when a later pass ends a step with more heap or less linear or VRAM free than pass 2 by more
than --slack KiB. Pass 1 is the warm-up (first loads of shared assets) and is shown only.
"""
import argparse
import re
import sys


def table(lines):
    rows, labels, p = {}, [], 0
    for line in lines:
        if 'autotest: pass ' in line:
            p = int(re.search(r'pass (\d+)', line).group(1)) - 1
        m = re.search(r'stats: \[(.*?)\] heap (\d+)K linfree (\d+)K vramfree (\d+)K', line)
        if m:
            rows[(p, m.group(1))] = tuple(int(m.group(i)) for i in (2, 3, 4))
            if m.group(1) not in labels:
                labels.append(m.group(1))
    return rows, labels, (max(k[0] for k in rows) + 1 if rows else 0)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('log')
    ap.add_argument('--slack', type=int, default=64)
    a = ap.parse_args()
    rows, labels, passes = table(open(a.log, errors='replace'))
    if passes < 3:
        sys.exit('need at least three passes (repeat 2)')
    print('step', *[f'pass{i + 1} heap/lin/vram' for i in range(passes)], sep='\t')
    bad = 0
    for label in labels:
        print(label[:44], *['%d/%d/%d' % rows[(i, label)] if (i, label) in rows else '-' for i in range(passes)],
              sep='\t')
        ref = rows.get((1, label))
        for i in range(2, passes):
            cur = rows.get((i, label))
            if ref and cur and (cur[0] - ref[0] > a.slack or ref[1] - cur[1] > a.slack or ref[2] - cur[2] > a.slack):
                print(f'DRIFT pass {i + 1} {label}: {ref} -> {cur}')
                bad += 1
    print('drift lines', bad)
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
