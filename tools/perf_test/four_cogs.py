"""Run a loopback-only four-Cog workload in headless Azahar.

Use the same external build lock as azahar_test.sh. Set TT_ETC, TT_DATA and
TMPDIR. Default is input only. --movies replays two scripted rounds through
the real client in response to its commands. No stock AI or persistence.
When software rendering runs far behind wall time, pass --guest-log with
the live SD log.txt path to timestamp the fixture in emulated time.
"""
import argparse
import asyncio
import os
from pathlib import Path
import re
import struct
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/nettest'))
import fake_server as fake

BATTLE = 200000030
TOKEN = 'local-four-cogs'


class GuestClock:
    """Centiseconds since the first observed guest log sample in this run."""

    def __init__(self, path):
        self.path = path
        self.start = None

    def __call__(self):
        # SD logs flush about once a guest second. Sample the same clock
        # for TimeManager and setState. Mixing in host time here can put
        # the next WaitForInput beyond its 20 s timeout after a long movie.
        with self.path.open('rb') as stream:
            stream.seek(max(0, stream.seek(0, os.SEEK_END) - 4096))
            samples = re.findall(rb'^\[(\d+)\] ', stream.read(), re.MULTILINE)
        if not samples:
            raise RuntimeError(f'No guest timestamps in {self.path}')
        now = int(samples[-1])
        if self.start is None:
            self.start = now
        return (now - self.start + 5) // 10


def generate(name, obj, **fields):
    cls = fake.CLS[name]
    header = struct.pack('<IIIH', obj, fake.DISTRICT_ID, fake.TTC, cls.getNumber())
    return fake.msg(fake.CLIENT_ENTER_OBJECT_REQUIRED, header + fake.required_blob(cls, False, fields))


class Toon(fake.Avatar):
    movies = False

    def required(self, owner_view):
        fields = {
            'setName': '("Test Toon")', 'setDNAString': f'({fake.dna_hex(self.dna)})',
            'setTutorialAck': '(1)', 'setHp': '(15)', 'setMaxHp': '(15)'}
        if self.movies:
            fields.update(setTrackAccess='([0, 0, 0, 1, 1, 1, 0])',
                          setExperience=f'({fake.dna_hex(struct.pack("<7H", 0, 0, 0, 120, 0, 0, 0))})',
                          setInventory=inventory(2))
        return fake.required_blob(fake.TOON, owner_view, fields)


def inventory(count):
    gags = bytearray(49)
    gags[3 * 7 + 1] = count
    return f'({fake.dna_hex(gags)})'


def movie(toon, suits, final):
    # DistributedBattleBaseAI.getMovie sends four slots per side. Group
    # Sound has no single target. The second hit defeats all four suits.
    fields = [1, [toon], suits, 0, 3, 1, -1, [6] * 4, 0, 0, [], 15 if final else 0, 0]
    fields += [-1, -1, -1, -1, [], 0, 0, [], 0, 0] * 3
    for i in range(4):
        fields += [-1, -1, -1, [], 0, 0, 0] if final else [i, 0, 0, [1], 0, 0, 0]
    return str(tuple(fields))


class Fixture(fake.ClientConn):
    phase = 'WaitForInput'
    rounds = 0

    def state(self, phase):
        self.phase = phase
        self.send(fake.set_field(BATTLE, fake.CLS['DistributedBattle'], 'setState',
                                 f'("{phase}", {fake.net_time16()})'))

    async def handle_field(self, doId, fnum, data):
        if doId != BATTLE or not self.avatar:
            return await super().handle_field(doId, fnum, data)
        field = fake.CLS['DistributedBattle'].getFieldByIndex(fnum)
        if not field or not field.isClsend() or not fake.unpack_ok(field, data):
            return await self.eject(113, 'invalid fixture battle update')
        name = field.getName()
        if not self.avatar.movies:
            return fake.log(f'fixture: {name} (holding input state)')
        fake.log(f'fixture: {self.phase} {name}')
        if self.phase == 'WaitForInput' and name == 'requestAttack':
            if struct.unpack('<bbi', data) != (3, 1, -1):
                return await self.eject(113, 'expected group Sound')
            self.rounds += 1
            self.send(fake.set_field(BATTLE, fake.CLS['DistributedBattle'], 'setMovie',
                                     movie(self.avatar.doId, self.suits, self.rounds == 2)))
            self.state('PlayMovie')
        elif self.phase == 'PlayMovie' and name == 'movieDone':
            self.send(fake.set_field(self.avatar.doId, fake.TOON, 'setInventory', inventory(2 - self.rounds)))
            self.send(fake.set_field(self.avatar.doId, fake.TOON, 'setHp', '(11)'))
            for suit in self.suits:
                self.send(fake.set_field(suit, fake.CLS['DistributedSuit'], 'setHP',
                                         '(6)' if self.rounds == 1 else '(0)'))
            self.state('WaitForInput' if self.rounds == 1 else 'Reward')
        elif self.phase == 'Reward' and name == 'rewardDone':
            self.state('Resume')
            self.send(fake.set_field(self.avatar.doId, fake.TOON, 'setBattleId', '(0)'))
        else:
            await self.eject(113, f'unexpected {name} during {self.phase}')

    async def add_interest(self, ctx, handle, parent, zone):
        if (parent, zone) != (fake.DISTRICT_ID, fake.TTC):
            return await super().add_interest(ctx, handle, parent, zone)
        self.interests[handle] = (parent, zone)
        self.send(fake.msg(fake.CLIENT_DONE_INTEREST_RESP, struct.pack('<IH', ctx, handle)))
        self.send(generate('DistributedSuitPlanner', fake.PLANNER_ID, setZoneId='(2100)'))
        suits = []
        for code, dept in ((b'f', b'c'), (b'cc', b's'), (b'sc', b'm'), (b'bf', b'l')):
            dna = fake.dna_hex(b's' + code.ljust(3, b'\0') + dept)
            suits.append(fake.SUIT_ID + len(suits))
            self.send(generate('DistributedSuit', suits[-1], setDNAString=f'({dna})',
                               setLevelDist='(1)', setHP='(12)', setSPDoId=f'({fake.PLANNER_ID})',
                               setPathState='(3)'))
        now = fake.net_time16()
        self.suits = suits
        members = f'({suits}, "", "", "0123", "", "9999", [{self.avatar.doId}], "", "", "0", "", {now})'
        self.send(generate('DistributedBattle', BATTLE, setZoneId='(2000)', setPosition='(0, 0, 4)',
                           setInitialSuitPos='(0, 8, 4)', setMembers=members,
                           setState=f'("WaitForInput", {now})'))
        self.send(fake.set_field(self.avatar.doId, fake.TOON, 'setBattleId', f'({BATTLE})'))
        fake.log(f'fixture: input round {BATTLE}, suits {suits}')


async def run(args):
    toon = Toon(100000100, 'Test Toon', fake.WALKER_DNA)
    toon.movies = args.movies
    fake.world.accounts[TOKEN] = [toon]

    async def connect(reader, writer):
        await Fixture(reader, writer, argparse.Namespace(clerks='')).run()

    # Let the OS reserve a private ephemeral port for this one process.
    async with await asyncio.start_server(connect, '127.0.0.1', 0) as server:
        port = server.sockets[0].getsockname()[1]
        step = 'idle,run forward' if args.capture else 'battle: sound'
        if args.movies:
            step = 'battle: sound,battle: drop,fight: rounds'
        env = dict(os.environ, TT_HOST='127.0.0.1', TT_PORT=str(port), TT_TOKEN=TOKEN,
                   TT_OFFLINE='', NEW3DS='', STEREO='', AUTOTEST_ONLY=step,
                   AUTOTEST_EXTRA='battle hold 2;shots off' if args.movies else
                   'battle hold 60' + ('' if args.capture else ';shots off'))
        proc = await asyncio.create_subprocess_exec(
            'bash', 'tools/dev/azahar_test.sh', str(args.app.resolve()), str(args.seconds),
            str(args.out.resolve()), cwd=ROOT, env=env)
        if await proc.wait():
            raise SystemExit('Azahar runner failed')
    log = (args.out / 'log.txt').read_text(errors='replace')
    for required in ('boot: Old 3DS', '(4 cogs, 1 toons)', 'battle: state WaitForInput (active 1)',
                     'shot_run_top.bin ok' if args.capture else 'stats: [battle: sound] fps',
                     'autotest: finished'):
        if required not in log:
            raise SystemExit(f'missing evidence: {required}')
    for i, code in enumerate(('f', 'cc', 'sc', 'bf')):
        if f'battle: cog {fake.SUIT_ID + i} {code} hp 12/12' not in log:
            raise SystemExit(f'missing participant: {code}')
    if args.movies:
        if any(log.count(key) != 2 for key in ('requestAttack track 3 level 1 target -1',
                                               'battle: movie:', ': movieDone')):
            raise SystemExit('expected two Sound rounds and acknowledgements')
        for key in (', 5 steps,', ', 1 steps,', ': rewardDone', f'battle: left {BATTLE}'):
            if key not in log:
                raise SystemExit(f'missing movie evidence: {key}')
    if ('battle: left' in log and not args.movies) or any(
            key in log for key in ('net: PARSE', 'net: EJECT', 'net: ejected', 'has no actor', ' (sad)')):
        raise SystemExit('battle lost or packet rejected')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('app', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('--seconds', type=int, default=66)
    parser.add_argument('--guest-log', type=Path, help='live game log.txt for slow emulation')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--capture', action='store_true')
    mode.add_argument('--movies', action='store_true', help='two scripted rounds, allow at least 100 seconds')
    args = parser.parse_args()
    if args.guest_log:
        # net_time16 derives its wrapped value from this same source.
        fake.net_time32 = GuestClock(args.guest_log)
    asyncio.run(run(args))
