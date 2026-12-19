"""Local Laff regression fixture. Run from the repo with the 3DS venv.

  .venv/bin/python -I -B tools/perf_test/laff_loopback.py --self-test
  .venv/bin/python -I -B tools/perf_test/laff_loopback.py travel verified.app new-output
  .venv/bin/python -I -B tools/perf_test/laff_loopback.py reconnect verified.app new-output

Uses the existing muted, hidden runner. Only server messages change HP.
This is an accelerated loopback simulation, not the production AI or its clock.
"""
from pathlib import Path
import argparse
import asyncio
import json
import os
import struct
import sys

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT
sys.path.insert(0, str(SRC / 'tools/perf_test'))
os.environ.setdefault('TT_ETC', str(SRC / 'ref/open-toontown/etc'))
from loopy import Fixture, TOKEN, fake

fake.log = lambda text: None
MANAGER = fake.CLS['SafeZoneManager']
TRAVEL = ('idle,travel: map,travel: approach linktunnel_tt_,travel: Loopy Lane,'
          'travel: Playground,travel: Punchline Place,travel: focus')
ENTER, EXIT = 'enterSafeZone', 'exitSafeZone'


class InjuredToon(fake.Avatar):
    hp = -1

    def required(self, owner_view):
        return fake.required_blob(fake.TOON, owner_view, {
            'setName': '("Test Toon")', 'setDNAString': f'({fake.dna_hex(self.dna)})',
            'setTutorialAck': '(1)', 'setHp': f'({self.hp})', 'setMaxHp': '(42)'})


class Health(Fixture):
    def __init__(self, reader, writer, mode, serial, delay=0.24):
        super().__init__(reader, writer, argparse.Namespace(clerks='', estate=False))
        self.manager = 200000050 + serial
        self.mode, self.serial, self.delay = mode, serial, delay
        self.events, self.totals, self.errors, self.jobs = [], [], [], []
        self.animations = []
        self.offered = False
        self.disconnected = False

    async def handle(self, body):
        if struct.unpack_from('<H', body)[0] == fake.CLIENT_DISCONNECT:
            self.disconnected = True
        await super().handle(body)

    def on_own_field(self, field, data):
        # ClientConn.handle_field has already validated the owner and DC layout.
        if field.getName() == 'setAnimState':
            size, = struct.unpack_from('<H', data)
            state = data[2:2+size].decode('ascii')
            if not self.animations or self.animations[-1]['state'] != state:
                row = dict(connection=self.serial, calls=len(self.events), zone=self.avatar.zone,
                           hp=self.avatar.hp, state=state)
                self.animations.append(row)
                print(f'connection {self.serial}: setAnimState {state} zone {self.avatar.zone} '
                      f'authoritative HP {self.avatar.hp}', flush=True)
        super().on_own_field(field, data)

    async def eject(self, code, reason):
        self.errors.append('protocol rejection ' + str(code))
        await super().eject(code, reason)

    async def add_interest(self, ctx, handle, parent, zone):
        if (parent, zone) == (fake.DISTRICT_ID, fake.UBER_ZONE) and not self.offered:
            self.generate('SafeZoneManager', self.manager, fake.UBER_ZONE)
            self.offered = True
        await super().add_interest(ctx, handle, parent, zone)

    def health(self, name, amount, total):
        av = self.avatar
        self.send(fake.set_field(av.doId, fake.TOON, name, f'({amount})'))
        self.send(fake.set_field(av.doId, fake.TOON, 'setHp', f'({total})'))
        av.hp = total
        self.totals.append(total)
        print(f'connection {self.serial}: {name}({amount}), authoritative HP {total}', flush=True)

    async def recover(self, defeat=False):
        # Defeat here is the damage/setHp pair, not a simulated battle movie.
        if defeat:
            await asyncio.sleep(self.delay)
            self.health('takeDamage', self.avatar.hp, -1)
        # Passive Toon-up from -1 goes to zero before the first positive point.
        for amount, total in [(1, 0), (1, 1), (26, 27)]:
            await asyncio.sleep(self.delay)
            if self.closed or self.events[-1] != ENTER:
                self.errors.append('left before recovery finished')
                return
            self.health('toonUp', amount, total)
            await self.w.drain()

    async def drop(self):
        await asyncio.sleep(self.delay * 3)
        print('Deliberate disconnect with HP still -1', flush=True)
        self.close()

    async def handle_field(self, doId, fnum, data):
        if doId != self.manager:
            return await super().handle_field(doId, fnum, data)
        field = MANAGER.getFieldByIndex(fnum)
        if not (self.avatar and self.offered and self.has_interest(fake.DISTRICT_ID, fake.UBER_ZONE)
                and field and field.isClsend() and field.getName() in (ENTER, EXIT)
                and not data and fake.unpack_ok(field, data)):
            return await self.eject(113, 'bad safe-zone message')
        event = field.getName()
        if event != (ENTER if len(self.events) % 2 == 0 else EXIT):
            return await self.eject(113, 'unbalanced safe-zone message')
        self.events.append(event)
        print(f'connection {self.serial}: {event}() zone {self.avatar.zone}', flush=True)
        if event != ENTER:
            return
        if self.mode == 'reconnect' and self.serial == 1:
            self.jobs.append(asyncio.create_task(self.drop()))
        elif len(self.events) == 1:
            self.jobs.append(asyncio.create_task(self.recover()))
        elif self.mode == 'travel' and len(self.events) == 3:
            self.jobs.append(asyncio.create_task(self.recover(defeat=True)))

    async def verify(self):
        await asyncio.gather(*self.jobs)
        if self.errors:
            raise ValueError(self.errors)
        want = [ENTER, EXIT, ENTER, EXIT, ENTER] if self.mode == 'travel' else [ENTER]
        if self.disconnected:
            want.append(EXIT)
        if self.events != want:
            raise ValueError(f'safe-zone calls: expected {want}, received {self.events}')
        hp = [0, 1, 27, -1, 0, 1, 27] if self.mode == 'travel' else ([] if self.serial == 1 else [0, 1, 27])
        if self.totals != hp:
            raise ValueError(f'expected HP {hp}, received {self.totals}')
        # Boot/reconnect and travel movies may send other states. Require an
        # ordinary positive-HP Happy update before the first playground exit.
        if hp and not any(a['state'] == 'Happy' and a['hp'] > 0 and a['calls'] == 1
                          and a['zone'] == fake.TTC for a in self.animations):
            raise ValueError(f'no Happy after initial recovery: {self.animations}')


def check_log(mode, log):
    for bad in ('PANIC:', 'load: failed', 'net: PARSE', 'net: ejected'):
        if bad in log:
            raise ValueError(bad)
    markers = ['laff -1/42', 'net: in zone 2000 of district']
    if mode == 'travel':
        if 'reconnect wait' in log:
            raise ValueError('unexpected reconnect')
        for street, control in ((2226, 'touch'), (2301, 'pad')):
            markers += [f'net: now in zone {street}', f'transition: tunnel in complete in zone {street}',
                        f'travel: Playground {control}', f'map: playground from {street} -> 2000',
                        'net: now in zone 2000', 'transition: teleport in complete in zone 2000']
    else:
        markers += ['laff -1/42', 'net: in zone 2000 of district']
    markers += ['autotest: finished']
    rest = log
    for marker in markers:
        _, found, rest = rest.partition(marker)
        if not found:
            raise ValueError('missing or out of order: ' + marker)
    for step in ('-1 -> 0', '0 -> 1'):
        marker = 'net: toonUp laff ' + step
        expected = 2 if mode == 'travel' else 1
        if log.count(marker) != expected:
            raise ValueError(f'expected {expected} occurrences of {marker}, got {log.count(marker)}')


async def run(args):
    title, out = args.title.resolve(), args.out.resolve()
    if title.suffix not in ('.app', '.3dsx') or not title.is_file() or out.exists():
        raise ValueError('expected an extracted title.app or development 3DSX and a fresh output path')
    fake.world.accounts[TOKEN] = [InjuredToon(100000100, 'Test Toon', fake.WALKER_DNA)]
    clients, errors = [], []

    async def connect(reader, writer):
        client = Health(reader, writer, args.mode, len(clients) + 1)
        clients.append(client)
        try:
            await client.run()
        except Exception as exc:
            errors.append(exc)

    async with await asyncio.start_server(connect, '127.0.0.1', 0) as server:
        env = dict(os.environ, TT_HOST='127.0.0.1', TT_PORT=str(server.sockets[0].getsockname()[1]),
                   TT_TOKEN=TOKEN, TT_OFFLINE='', NEW3DS='', STEREO='', AUTOTEST_FROM='', AUTOTEST_UNTIL='',
                   AUTOTEST_ONLY=TRAVEL if args.mode == 'travel' else 'view: ttc_near',
                   AUTOTEST_EXTRA='shots on' if args.shots else 'shots off')
        proc = await asyncio.create_subprocess_exec('bash',
            str(ROOT / 'tools/dev/azahar_test.sh'), str(title), '155', str(out), cwd=SRC, env=env)
        if await proc.wait():
            raise RuntimeError('hidden runner failed')
    (out / 'animations.json').write_text(json.dumps(
        [a for client in clients for a in client.animations], indent=2) + '\n')
    if errors:
        raise errors[0]
    if len(clients) != (1 if args.mode == 'travel' else 2):
        raise ValueError(f'unexpected connection count: {len(clients)}')
    for client in clients:
        await client.verify()
    check_log(args.mode, (out / 'log.txt').read_text())
    print('Laff loopback PASS:', args.mode)


async def self_test():
    # In-memory transport exercises actual DC serialization and decoding.
    class Capture:
        def __init__(self):
            self.packets = []
        def get_extra_info(self, name):
            return 'in-memory'
        def write(self, msg):
            assert len(msg) == struct.unpack_from('<H', msg)[0] + 2
            self.packets.append(msg[2:])
        def close(self):
            pass
        async def drain(self):
            pass

    for mode, serial in [('travel', 1), ('reconnect', 1), ('reconnect', 2)]:
        writer = Capture()
        c = Health(None, writer, mode, serial, delay=0)
        c.avatar = InjuredToon(100000100, 'Test Toon', fake.WALKER_DNA)
        assert c.avatar.required(True)
        c.avatar.zone = fake.TTC
        c.hello = True
        c.token = TOKEN
        await c.add_interest(1, 1, fake.DISTRICT_ID, fake.UBER_ZONE)
        assert writer.packets[0] == fake.msg(fake.CLIENT_ENTER_OBJECT_REQUIRED,
            struct.pack('<IIIH', c.manager, fake.DISTRICT_ID, fake.UBER_ZONE, MANAGER.getNumber()))
        writer.packets.clear()
        events = [ENTER, EXIT, ENTER, EXIT, ENTER] if mode == 'travel' else [ENTER]
        for event in events:
            await c.handle(fake.set_field(c.manager, MANAGER, event, '()'))
            if len(c.events) == 1:
                await c.handle(fake.set_field(c.avatar.doId, fake.TOON, 'setAnimState', '("Sad", 1.0, 0)'))
            await asyncio.gather(*c.jobs)
            if len(c.events) == 1 and c.avatar.hp > 0:
                for _ in range(2):
                    await c.handle(fake.set_field(c.avatar.doId, fake.TOON, 'setAnimState', '("Happy", 1.0, 0)'))
        if c.totals:  # the first reconnect session is dropped by the server
            await c.handle(fake.set_field(c.manager, MANAGER, EXIT, '()'))
            await c.handle(fake.msg(fake.CLIENT_DISCONNECT))
        await c.verify()
        states = [('Sad', -1)] + ([('Happy', 27)] if c.totals else [])
        assert [(a['state'], a['hp']) for a in c.animations] == states
        hp = fake.TOON.getFieldByName('setHp').getNumber()
        assert [struct.unpack_from('<h', m, 8)[0] for m in writer.packets if struct.unpack_from('<H', m, 6)[0] == hp] == c.totals
    print('In-memory DC fixture PASS')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode', choices=['travel', 'reconnect'], nargs='?')
    parser.add_argument('title', type=Path, nargs='?')
    parser.add_argument('out', type=Path, nargs='?')
    parser.add_argument('--shots', action='store_true')
    parser.add_argument('--self-test', action='store_true')
    args = parser.parse_args()
    if not args.self_test and not all((args.mode, args.title, args.out)):
        parser.error('supply mode, title and output or --self-test')
    asyncio.run(self_test() if args.self_test else run(args))
