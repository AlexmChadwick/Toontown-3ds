"""Run .venv/bin/python -I -B tools/boat_test/check_riders.py from the checkout.
Bake disposable collision data for the deck, the shore and the flat piers.
"""
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from check_paths import ROOT, ShowBase, dock
from panda3d.core import NodePath
import collide


def bake(app, folder):
    zone = dock(app, ROOT / 'ref/resources')
    boat = zone.find('**/donalds_boat')
    boat.detachNode()
    piers = NodePath('piers')
    for name, heading in (('east_pier', -90), ('west_pier', 90)):
        pier = zone.find('**/' + name)
        pier.setHpr(zone, heading, 0.25, 0)
        placement = pier.getMat(zone)
        pier.reparentTo(piers)
        pier.setMat(placement)
    files = []
    for node, name in ((boat, 'deck'), (zone, 'shore'), (piers, 'piers')):
        path = folder / (name + '.ttc')
        collide.extract(node, fallback_floor=False).write(str(path), cell_size=8, max_bytes=1024*1024)
        files.append(path)
    return files


if __name__ == '__main__':
    with TemporaryDirectory() as output:
        folder = Path(output)
        app = ShowBase()
        try:
            files = bake(app, folder)
        finally:
            app.destroy()
        executable = folder / 'rider'
        subprocess.run([
            os.environ.get('CXX', 'clang++'), '-std=c++17', '-Wall', '-Wextra', '-Werror',
            '-fno-rtti', '-fno-exceptions', '-Isource', '-Itools/perf_test/stubs', '-Itools/perf_test/renderer',
            '-include', HERE / 'player_host.h', 'source/world/player.cpp', 'source/world/collision.cpp',
            'tools/collision_test/log_stub.cpp', HERE / 'rider.cpp', '-o', executable,
        ], cwd=ROOT, check=True)
        subprocess.run([executable, *files], check=True)
