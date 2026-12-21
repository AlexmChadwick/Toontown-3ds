"""Check a bundled Old 3DS recovery capture at 30 or 60.

Use the local Loopy fixture and select 'tab: map (teleport),move: teleport,recover:'
with shots off. Have the fixture eject the Toon on arrival in the quiet zone or
after its first stationary pose in the Dock. The script waits on the title and
touches Play offline, then walks forward across Central. Pass the resulting
log.txt to this tool. To check a departure on deck add 'see boat,ride boat'
before 'recover:' and eject after the Toon boards. A negative control is a launch without an ejection.
"""
from pathlib import Path
import re
import sys

from frame_report import samples


def check(text):
    list(samples(text))  # also require normal autotest completion
    if any(bad in text for bad in ('PANIC:', 'load: failed', 'autotest: TIMEOUT', 'shot: ')):
        raise ValueError('failed or captured run')
    if text.count('net: ejected') != 1:
        raise ValueError('expected one forced return to the title')
    tail = text.split('net: ejected')[1]
    if 'prof: late ' in tail:
        raise ValueError('late frame during or after the return to the title')
    if "autotest: step " in text and "'ride boat'" in text:
        if 'deck loaded' not in text or 'travel: released Dock ferry on disconnect' not in tail:
            raise ValueError('no ferry cleanup')
    elif 'travel: abandoned load card, controls released' not in tail:
        raise ValueError('no load card cleanup')
    for marker in ('fe_theme.tsnd (',
                   "'recover: offline'", 'place: prepared metadata for zone 2000',
                   'place: zone 2000 streamed', 'entry: zone 2000 foreground ready=1',
                   'ttc_nbrhood.tsnd ('):
        _, found, tail = tail.partition(marker)
        if not found:
            raise ValueError('missing or out of order ' + marker)
    y = [float(p) for p in re.findall(r'stats: \[recover: move\] heap .* pos [-.0-9]+,([-.0-9]+),', tail)]
    if len(y) < 2 or y[-1] - y[0] <= 3:
        raise ValueError('controls did not resume')
    print('Central ready, controls resumed, forward distance %.1f' % (y[-1] - y[0]))


if __name__ == '__main__':
    check(Path(sys.argv[1]).read_text())
