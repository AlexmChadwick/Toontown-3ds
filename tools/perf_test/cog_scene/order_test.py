#!/usr/bin/env python3
"""Source rules the picture test cannot see: the main loop's draw order, and no
unload or load call inside a LinearGuard scope (the lock is not recursive)."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
# Each of these takes the linear lock itself.
TAKES_LOCK = re.compile(r'\b(?:unload\w*|load\w*|reserveWindow|linearFreeBytes|cancelPreparedSfx|freeSfx)\s*\(')
# citro2d and citro3d calls do not know about our lock.
FOREIGN = re.compile(r'\bC[23]D_\w+\s*\(')


def strip(text):
    return re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"', lambda m: re.sub(r'[^\n]', ' ', m.group()), text, flags=re.DOTALL)


def guarded(text):
    """(line, code) of every LinearGuard's scope, from the guard to its closing brace."""
    for m in re.finditer(r'\bLinearGuard\s+\w+\s*;', text):
        depth, end = 0, m.end()
        while end < len(text) and depth >= 0:
            depth += {'{': 1, '}': -1}.get(text[end], 0)
            end += 1
        yield text.count('\n', 0, m.start()) + 1, text[m.end():end]


def main():
    sample = '{ LinearGuard g; if (x) { free(p); } dst.unload(); }'
    assert [bool(TAKES_LOCK.search(code)) for _, code in guarded(sample)] == [True]
    scopes, bad = 0, []
    for path in sorted((ROOT / 'source').rglob('*')):
        if path.suffix not in ('.cpp', '.h'):
            continue
        for line, code in guarded(strip(path.read_text())):
            scopes += 1
            call = TAKES_LOCK.search(FOREIGN.sub('', code))
            if call:
                bad.append(f'{path.relative_to(ROOT)}:{line}: {call.group()}) inside a LinearGuard')
    assert scopes > 30, scopes
    assert not bad, '\n'.join(bad)

    text = (ROOT / 'source/main.cpp').read_text()
    order = ('if (!::tt::gpu::frameBegin()) continue;\n        tt::prof::lap(tt::prof::kWait);',
             'const uint32_t drawMs =', 'cogBuildings.pumpAssets(net, drawMs)', 'cogInterior.pumpAssets()',
             'for (int e = 0; e < eyes; e++)', 'renderer.beginWorld(target, player.cameraEye()',
             'cogInterior.draw(renderer, drawMs)', 'sky.draw(renderer, player.cameraEye(), water.fogActive())',
             'cogBuildings.drawFacades(renderer, net, drawMs)',
             'place.draw(renderer, player.cameraEye());\n                if (autotest.traceOrbit()',
             'cogBuildings.draw(renderer, net, drawMs)', 'renderer.endWorld()')
    at = []
    for call in order:
        assert text.count(call) == 1, f'expected one {call}'
        at.append(text.index(call))
    assert at == sorted(at), dict(zip(order, at))
    print(f'Cog draw order and {scopes} lock scopes: PASS')


if __name__ == '__main__':
    main()
