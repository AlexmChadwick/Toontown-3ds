"""Compare the checked-in 3DS paths with DistributedBoat in assembled zone 1000.
Run .venv/bin/python -I -B tools/boat_test/check_paths.py at the checkout root.
"""
import math
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/pipeline'))
from panda3d.core import Point3, loadPrcFileData

loadPrcFileData('', 'window-type none\naudio-library-name null\nnotify-level error\nmodel-cache-dir')
from direct.showbase.ShowBase import ShowBase
from direct.directutil import Mopath
import assemble
import dna
import street_catalog


def dock(base, resources):
    store = dna.Storage(base.loader, str(resources))
    _, storages, source = street_catalog.paths(1000)
    for name in storages:
        store.load(str(resources / name))
    return assemble.assemble(dna.parse_file(resources / source), store)[0]


def check_path(boat, root, resources, direction, header):
    path = Mopath.Mopath()
    path.loadFile(str(resources / ('phase_6/paths/dd-' + direction + '.bam')))
    key = 'kBoat' + direction.replace('-', '').upper()
    samples = header.split(' ' + key + '[')[1].split('};')[0]
    rows = re.findall(r'\{([^{}]+)\}', samples)
    assert len(rows) == int(path.getMaxT() / 0.1) + 2
    # Arbitrary off-centre deck point to catch a wrong heading as well as translation.
    point = Point3(1, 8, 3.93)
    for i, row in enumerate(rows):
        path.goTo(boat, min(path.getMaxT(), i * 0.1))
        pos = boat.getPos(root)
        x, y, z, h = (float(v.strip().rstrip('f')) for v in row.split(','))
        assert (Point3(x, y, z) - pos).length() < 0.001, (key, i, pos, row)
        angle = math.radians(h)
        c, s = math.cos(angle), math.sin(angle)
        rider = Point3(x + c - 8*s, y + s + 8*c, z + 3.93)
        assert (rider - root.getRelativePoint(boat, point)).length() < 0.002, (key, i)
        assert 5.7 < rider.z < 5.8
    print(direction, len(rows), 'zone positions and rider transforms passed')


if __name__ == '__main__':
    resources = ROOT / 'ref/resources'
    app = ShowBase()
    try:
        zone = dock(app, resources)
        actor = zone.find('**/donalds_boat')
        source = (ROOT / 'source/world/boat_paths.h').read_text()
        for leg in ('e-w', 'w-e'):
            check_path(actor, zone, resources, leg, source)
    finally:
        app.destroy()
