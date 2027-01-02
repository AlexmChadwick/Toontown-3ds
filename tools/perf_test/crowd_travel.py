"""Exercise the 48 remote slots during travel on a private loopback fixture.

Read a log with Python alone, or use the repo venv and a full-game title to run.
The default Azahar runner uses the existing SD frame rate. --target checks it.
A custom isolated Python runner receives the title, timeout and new output path,
plus QA_FPS and QA_STEREO. Never run a second instance alongside a capture.

  python3 -I -B tools/perf_test/crowd_travel.py --hq --stereo output/log.txt
  .venv/bin/python -I -B tools/perf_test/crowd_travel.py --run title.app output

The fixture uses simulated peers, not 48 game clients. A saved client log alone
proves table occupancy and pacing. Live runs also check the outgoing move counts.
"""
import argparse
import asyncio
import math
import os
from pathlib import Path
import re
from statistics import mean
import struct
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/perf_test'))
from frame_report import MOTION, STREETS, TARGET, samples

PEERS = 48
FIRST = 100001000
DOORS = ('inside front', 'outside back', 'inside back', 'outside front')


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def selection(hq):
    # The handheld silently truncates "only" at 191 bytes. Keep both routes
    # short enough that the final prefix cannot accidentally select all travel.
    filters = ['travel:'] if hq else [
        'stride:', 'travel: map', 'travel: approach linktunnel_tt_', 'travel: Loopy',
        'travel: P', 'travel: focus']
    result = ','.join([*MOTION, *filters])
    require(len(result.encode()) <= 191, 'autotest selection too long')
    return result


def check_route(log, hq):
    zones = [('tunnel', 2226)]
    if hq:
        zones += [('door', 2742), ('door', 2200)] * 2
    zones += [('teleport', 2000), ('tunnel', 2301), ('teleport', 2000)]
    expected = []
    for kind, number in zones:
        expected.extend([f'transition: {kind} out start -> zone {number}', f'load: cover zone {number}',
                         f'net: now in zone {number}', f'transition: {kind} in complete in zone {number}'])
    crossings = re.findall(r'(?:transition: \w+ (?:out start ->|in complete in)|load: cover|net: now in) zone \d+',
                           log)
    require(crossings == expected, 'incomplete, extra or out-of-order zone crossings')

    # The table can partially fill before the network announces a zone. Only
    # require stable counts after arrival, until the next departure starts.
    sections = re.split(r'transition: \w+ in complete in zone \d+', log)
    full = []
    for zone, section in zip([2000] + [z for _, z in zones], sections):
        stable = re.split(r'transition: \w+ out start', section, maxsplit=1)[0]
        counts = [int(n) for n in re.findall(r' remote (\d+) pos ', stable)]
        want = PEERS if zone == 2000 else 0
        require(len(counts) >= 2 and all(n == want for n in counts),
                f'expected {want} remote slots in zone {zone}, got {counts}')
        if want:
            full.append(len(counts))

    markers = ['net: in zone 2000 of district', 'with 48 toons', " 'travel: Loopy Lane'",
               'transition: tunnel in complete in zone 2226']
    if hq:
        for direction, (_, zone) in zip(DOORS, zones[1:5]):
            markers.extend([f" 'travel: {direction}'", f'transition: door in complete in zone {zone}'])
    markers.extend([" 'travel: Playground touch'", f'map: playground from {2200 if hq else 2226} -> 2000',
                    'transition: teleport in complete in zone 2000', " 'travel: Punchline Place'",
                    'transition: tunnel in complete in zone 2301', " 'travel: Playground pad'",
                    'padnav: tab_map activate 100', 'map: playground from 2301 -> 2000',
                    'transition: teleport in complete in zone 2000', 'autotest: finished'])
    for marker in markers:
        _, found, log = log.partition(marker)
        require(found, 'missing or out of order: ' + marker)
    return full


def check(log, *, hq=False, stereo=False, new=False, target=60):
    for error in ('PANIC:', 'load: failed', 'net: PARSE', 'net: ejected', 'reconnect wait',
                  'ndspInit failed', 'audio: cannot open', 'not enough linear memory', 'shot: ',
                  'autotest: TIMEOUT', 'assets: batch failed'):
        require(error not in log, error)
    profile = 'New' if new else 'Old'
    for marker in (f'boot: {profile} 3DS,', 'boot: game data bundled', 'audio: DSP memory mapped',
                   'laff 27/42', 'autotest: start world script'):
        require(log.count(marker) == 1, 'missing or duplicate: ' + marker)
    require(re.findall(r'stereo: (.*)', log) == [f'enabled (slider {int(stereo)}.00)'], 'wrong stereo mode')
    require(TARGET.findall(log) == [str(target)], 'unexpected frame rate or switch')
    rows = list(samples(log))
    require(rows and rows[0][0] == 'idle' and rows[0][-1] == 'startup', 'missing startup sample')
    require(all(r[2] and r[4] and r[5] for r in rows), 'empty frame measurement')
    times = [int(t) for t in re.findall(r'^\[(\d+)\] pacing: ', log, re.M)]
    skipped = re.findall(r'cmdbuf \d+% skipped (\d+) ', log)
    slots = re.findall(r' toons (\d+) remote (\d+) pos ', log)
    require(len(rows) == len(times) == len(skipped) == len(slots), 'missing sample data')
    require(all(int(n) == 0 for n in skipped), 'skipped model submissions')
    require(all(int(n) == 0 and int(count) <= PEERS for n, count in slots), 'invalid stress or remote count')
    # A missing first row would silently relabel a measured window as startup.
    start = re.search(r"^\[(\d+)\] autotest: step 0 'idle'", log, re.M)
    end = re.search(r'^\[(\d+)\] autotest: finished', log, re.M)
    require(start and end and 0 <= times[0] - int(start[1]) < 1500 and 0 <= int(end[1]) - times[-1] < 1200,
            'missing start or end of counters')
    require(all(800 < b - a < 1800 for a, b in zip(times, times[1:])), 'gap in one-second counters')
    full = check_route(log, hq)
    first, *rest = rows
    measured = set(r[0] for r in rest)
    required = [*MOTION[1:], *STREETS]
    if hq:
        required.extend('travel: ' + direction for direction in DOORS)
    require(set(required) <= measured, 'missing motion or travel measurement')
    starts = sum(r[2] for r in rest)
    late = sum(r[3] for r in rest)
    rates = [r[5] for r in rest]
    print(f'{profile} {target} fps, startup {first[3]}/{first[2]} late, stable full-table windows {full}')
    print(f'After startup {len(rest)} windows, {late}/{starts} late, longest {max(r[4] for r in rest)} VBlanks, '
          f'{mean(rates):.2f} mean fps, {min(rates):.1f} min')
    # Script length is about 59 seconds, or 86 with doors. Require at least
    # 56 or 83 complete seconds after startup, even if counters were dropped.
    require(len(rest) >= (83 if hq else 56), 'short route')
    require(not late, 'late starts in ' + ', '.join(r[0] for r in rest if r[3]))
    # A missed start near the end of the route may fall after the last
    # complete counter. Reject it even though no next sample was emitted.
    require('prof: late ' not in log.partition('pacing: ')[2], 'late trace outside measured windows')
    require(all(target - 2 <= r[2] <= target + 2 and target - 2 <= r[5] <= target + 2 for r in rest),
            'frame counts or measured rate outside the target cadence')
    return starts


def position(index, tick):
    angle = math.tau * ((index % 12) / 12 + tick / 60 + (index // 12) * 0.032)
    radius = 7 + (index // 12) * 4
    return radius * math.cos(angle), radius * math.sin(angle) - 5, (math.degrees(angle) + 180) % 360


def crowd_class(base, fake):
    class Crowd(base):
        def __init__(self, reader, writer):
            super().__init__(reader, writer, argparse.Namespace(clerks='', estate=False))
            self.updates = []
            self.timer = None

        def close(self):
            if self.timer:
                self.timer.cancel()
            super().close()

        def send(self, body):
            # The emulator can quit partway through a batch. Avoid handing
            # subsequent packets to a transport that has begun closing.
            if not self.w.is_closing():
                super().send(body)

        def update(self, handle, visit):
            if (self.closed or self.w.is_closing() or visit != len(self.updates) or
                    self.interests.get(handle) != (fake.DISTRICT_ID, fake.TTC)):
                return
            stamp = fake.net_time16()
            tick = self.updates[-1] + 1
            for i in range(PEERS):
                if self.w.is_closing():
                    return
                x, y, h = position(i, tick)
                self.send(fake.set_field(FIRST + i, fake.TOON, 'setSmPosHpr',
                                         f'({x:.2f}, {y:.2f}, 3.3, {h:.2f}, 0, 0, {stamp})'))
            self.updates[-1] = tick
            self.timer = asyncio.get_running_loop().call_later(0.2, self.update, handle, visit)

        async def add_interest(self, ctx, handle, parent, zone):
            if (parent, zone) == (fake.DISTRICT_ID, fake.TTC):
                if self.timer:
                    self.timer.cancel()
                self.updates.append(0)
                for i in range(PEERS):
                    av = fake.Avatar(FIRST + i, f'Runner {i}', fake.WALKER_DNA if i % 2 else fake.STANDER_DNA)
                    x, y, h = position(i, 0)
                    stamp = fake.net_time16()
                    blob = struct.pack('<IIIH', av.doId, parent, zone, fake.TOON.getNumber()) + av.required(False)
                    blob += fake.other_blob(fake.TOON, [
                        ('setAnimState', f'("run", 1.0, {stamp})'), ('setParent', '(2)'),
                        ('setComponentX', f'({x:.2f})'), ('setComponentY', f'({y:.2f})'),
                        ('setComponentZ', '(3.3)'), ('setComponentH', f'({h:.2f})'),
                        ('setComponentT', f'({stamp})')])
                    self.send(fake.msg(fake.CLIENT_ENTER_OBJECT_REQUIRED_OTHER, blob))
                self.timer = asyncio.get_running_loop().call_later(0.2, self.update, handle, len(self.updates))
            await super().add_interest(ctx, handle, parent, zone)

    return Crowd


async def run(args):
    os.environ.setdefault('TT_ETC', str(ROOT / 'ref/open-toontown/etc'))
    from loopy import Fixture, TOKEN, Toon, fake
    fake.log = lambda line: None
    fake.world.accounts[TOKEN] = [Toon(100000100, 'Test Toon', fake.WALKER_DNA)]
    crowd = crowd_class(Fixture, fake)
    clients = []

    async def connect(reader, writer):
        client = crowd(reader, writer)
        clients.append(client)
        await client.run()

    app, out = args.run.resolve(), args.path.resolve()
    require(app.is_file() and app.suffix == '.app', 'supply a full-game .app title')
    require(not out.exists(), 'use a new output directory')
    runner = ([sys.executable, '-I', '-B', str(args.runner.resolve())] if args.runner else
              ['bash', 'tools/dev/azahar_test.sh'])
    async with await asyncio.start_server(connect, '127.0.0.1', 0) as server:
        env = dict(os.environ, TT_HOST='127.0.0.1', TT_PORT=str(server.sockets[0].getsockname()[1]),
                   TT_TOKEN=TOKEN, TT_OFFLINE='', AUTOTEST_FE='', AUTOTEST_FROM='', AUTOTEST_UNTIL='',
                   AUTOTEST_ONLY=selection(args.hq), AUTOTEST_EXTRA='shots off', NEW3DS='1' if args.new else '',
                   STEREO='1' if args.stereo else '', QA_STEREO='1' if args.stereo else '', DEPTH='100',
                   QA_FPS=str(args.target), RESUME_FPS='')
        proc = await asyncio.create_subprocess_exec(*runner, str(app), str(args.seconds), str(out),
                                                    cwd=ROOT, env=env)
        require(await proc.wait() == 0, 'Azahar runner failed')
    require(len(clients) == 1, 'expected one client session')
    updates = clients[0].updates
    require(len(updates) == 3 and min(updates) >= 5 and sum(updates) >= 21,
            f'insufficient movement broadcasts per visit: {updates}')
    print(f'Generated {PEERS} remote Toons per visit, movement batches {updates}')
    return out / 'log.txt'


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('path', type=Path, help='existing log or new output directory for --run')
    parser.add_argument('--run', type=Path, metavar='TITLE', help='run the loopback fixture in Azahar')
    parser.add_argument('--runner', type=Path, help='isolated Python test runner, defaults to tools/dev/azahar_test.sh')
    parser.add_argument('--seconds', type=int, default=180)
    parser.add_argument('--target', type=int, choices=(30, 60), default=60)
    parser.add_argument('--stereo', action='store_true', help='require slider at full depth')
    parser.add_argument('--new', action='store_true', help='use the New 3DS profile')
    parser.add_argument('--hq', action='store_true', help='also cross both Loopy HQ doors in both directions')
    args = parser.parse_args()
    try:
        require(args.run or not args.runner, '--runner needs --run')
        require(args.seconds > 0, 'expected a positive timeout')
        log_path = asyncio.run(run(args)) if args.run else args.path
        check(log_path.read_text(), hq=args.hq, stereo=args.stereo, new=args.new, target=args.target)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
