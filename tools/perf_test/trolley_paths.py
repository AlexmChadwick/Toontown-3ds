"""Run from checkout root, optionally passing the full game data directory."""
import re
import sys
from pathlib import Path


def check(data=None):
    folder = Path('source/game')
    session = (folder / 'minigame_session.cpp').read_text()
    root = re.search(r'kDir = "([^"]+)";', session)[1]
    assert root == 'sdmc:/3ds/toontown3ds/data/minigames/'
    checked = set()
    for file in sorted(folder.glob('*_game.cpp')):
        text = file.read_text()
        formats = re.findall(r'snprintf\(path, sizeof\(path\), "([^"]+\.ttm)", (?:root|kDir)\b', text)
        for fmt in formats:
            assert fmt.startswith('%s') and not fmt.startswith('%s/'), (file, root, fmt)
            names = [fmt[2:]]
            if file.stem == 'ice_game' and '%s' in names[0]:
                names = [names[0] % s for s in ('ice_crate', 'ice_tirestack')]
            for name in names:
                if '%' in name:
                    continue
                checked.add(name)
                if data is not None:
                    path = data / 'minigames' / name
                    assert path.is_file() and path.stat().st_size, path
    assert {'race_track.ttm', 'ice_crate.ttm', 'ice_tirestack.ttm',
            'tag_arena.ttm', 'pattern_stage.ttm'} <= checked
    print('Checked minigame path joins and', len(checked), 'distinct fixed model names')


if __name__ == '__main__':
    check(Path(sys.argv[1]) if len(sys.argv) > 1 else None)
