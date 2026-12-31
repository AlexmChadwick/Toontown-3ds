"""Replay one targeted HQ ride in Old 3DS Azahar on Linux, without a live AI.

Use a full SD bake and a local .3dsx. Set TT_ETC to the pinned DC directory
and TT_DATA to the absolute data path when running outside the main checkout.
Use --ready to generate entrance objects and verify the first visible pose.
The fixture never starts combat.
"""
import argparse
import asyncio
import os
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/nettest'))
sys.path.insert(0, str(ROOT / 'tools/pipeline'))
import bake_facility_floors as floors
import fake_server as fake

ELEVATOR = 200000331
DESTINATION = 61001
SCENE = 200000332
BOSSES = {'vp': 'DistributedSellbotBoss', 'cfo': 'DistributedCashbotBoss'}
FLOORS = {'mint': ('mint', 'Mint', 12500), 'law': ('stage', 'Stage', 13300),
          'golf': ('club', 'CountryClub', 10500)}
TOKEN = 'local-hq-replay'
# Zone, DC class, targeted field, existing autotest steps and entrance selector.
RIDES = {
    'vp': (11100, 'DistributedVPElevator', 'setBossOfficeZone', 'boss: board', {}),
    'cfo': (12100, 'DistributedCFOElevator', 'setBossOfficeZone', 'cfo: board', {}),
    'cj': (13100, 'DistributedCJElevator', 'setBossOfficeZone', 'cj: board', {}),
    'ceo': (10100, 'DistributedBBElevator', 'setBossOfficeZone', 'ceo: board', {}),
    'factory': (11200, 'DistributedFactoryElevatorExt', 'setFactoryInteriorZone',
                'go factory,factory: board', {'setEntranceId': '(0)'}),
    'mint': (12000, 'DistributedMintElevatorExt', 'setMintInteriorZone',
             'go mint,mint: board', {'setMintId': '(12500)'}),
    'law': (13200, 'DistributedLawOfficeElevatorExt', 'setLawOfficeInteriorZone',
            'go da office,da office: board', {'setEntranceId': '(0)'}),
    'golf': (10000, 'DistributedCogKart', 'setCountryClubInteriorZone',
             'go country club,club: board', {'setCountryClubId': '(10500)', 'setPosHpr': '(2,3,1,0,0,0)'}),
}


class MaxToon(fake.Avatar):
    def required(self, owner_view):
        return fake.required_blob(fake.TOON, owner_view, {
            'setName': '("Test Toon")', 'setDNAString': f'({fake.dna_hex(self.dna)})',
            'setHp': '(137)', 'setMaxHp': '(137)', 'setTutorialAck': '(1)',
            'setCogParts': '([131071,130175,56447,56411])', 'setCogLevels': '([49,49,49,49])',
            'setCogTypes': '([7,7,7,7])', 'setCogMerits': '([0,0,0,0])',
        })


def entrance(route: str, avatar: int) -> list[bytes]:
    """Generate only the objects needed to load the actual arena or first floor."""
    def generate(obj, name, required, other=()):
        cls = fake.CLS[name]
        header = struct.pack('<IIIH', obj, fake.DISTRICT_ID, DESTINATION, cls.getNumber())
        return fake.msg(fake.CLIENT_ENTER_OBJECT_REQUIRED_OTHER,
                        header + fake.required_blob(cls, False, required) + fake.other_blob(cls, other))

    if route in BOSSES:
        return [generate(SCENE, BOSSES[route], {}, [('setState', '("WaitForToons")'),
                         ('setToonIds', f'([{avatar}],[{avatar}],[])')])]
    level = {'setLevelZoneId': f'({DESTINATION})', 'setPlayerIds': f'([{avatar}])'}
    if route == 'factory':
        return [generate(SCENE, 'DistributedFactory', dict(level, setFactoryId='(11500)'))]

    kind, cls, layout = FLOORS[route]
    data = Path(os.environ.get('TT_DATA', ROOT / 'sdmc-out/3ds/toontown3ds/data'))
    blob = (data / f'level/floors/{kind}_{layout}_0_0.tlf').read_bytes()
    header = floors.HEADER.unpack_from(blob)
    if header[:2] != (floors.MAGIC, floors.VERSION) or header[3] != layout:
        raise ValueError('Wrong floor file')
    rooms: list[bytes] = []
    ids: list[int] = []
    key = f'set{cls}Id'
    for i in range(header[6]):
        piece = floors.PIECE.unpack_from(blob, header[9] + i * floors.PIECE.size)
        if piece[2]:  # hallway
            continue
        ids.append(SCENE + 1 + len(ids))
        fields = dict(level, setRoomId=f'({piece[4]})', setRoomNum=f'({i})')
        fields[key] = f'({layout})'
        rooms.append(generate(ids[-1], f'Distributed{cls}Room', fields))
    fields = {key: f'({layout})', 'setZoneId': f'({DESTINATION})'}
    return rooms + [generate(SCENE, f'Distributed{cls}', fields, [('setRoomDoIds', f'({ids})')])]


async def run(args: argparse.Namespace) -> None:
    origin, name, field, steps, fields = RIDES[args.route]
    cls = fake.CLS[name]
    toon = MaxToon(100000100, 'Test Toon', fake.WALKER_DNA)
    fake.world.accounts[TOKEN] = [toon]
    visits: list[int] = []
    events: list[str] = []
    scene = entrance(args.route, toon.doId) if args.ready else []

    class Fixture(fake.ClientConn):
        def on_own_field(self, f, data):
            if visits and f.getName() == 'setParent':
                events.append(f'parent {struct.unpack("<I", data)[0]}')
            if toon.zone == DESTINATION and f.getName() == 'setSmPosHpr' and 'pose' not in events:
                events.append('pose')
            super().on_own_field(f, data)

        async def handle(self, body):
            if scene and struct.unpack_from('<H', body)[0] == 201:  # CLIENT_ADD_INTEREST_MULTIPLE
                ctx, handle, parent, count = struct.unpack_from('<IHIH', body, 2)
                zones = struct.unpack_from(f'<{count}I', body, 14)
                if parent != fake.DISTRICT_ID or not zones or zones[0] != DESTINATION:
                    return await self.eject(113, 'Unexpected level interest')
                self.send(fake.msg(fake.CLIENT_DONE_INTEREST_RESP, struct.pack('<IH', ctx, handle)))
                return
            await super().handle(body)

        async def handle_field(self, doId, fnum, data):
            if doId == SCENE and scene and args.route in BOSSES:
                action = fake.CLS[BOSSES[args.route]].getFieldByIndex(fnum)
                if not action or not action.isClsend() or not fake.unpack_ok(action, data):
                    return await self.eject(113, 'Invalid boss update')
                if action.getName() == 'avatarEnter':
                    events.append('avatarEnter')
                return
            if doId != ELEVATOR:
                return await super().handle_field(doId, fnum, data)
            request = cls.getFieldByIndex(fnum)
            if (not request or not request.isClsend() or request.getName() != 'requestBoard'
                    or not fake.unpack_ok(request, data) or self.avatar is not toon or toon.zone != origin):
                return await self.eject(113, 'Unexpected elevator request')
            visits.append(origin)
            # TCP framing cannot guarantee the client's pump boundaries.
            self.send(fake.set_field(ELEVATOR, cls, 'fillSlot2', f'({toon.doId},0)'))
            clear = fake.set_field(ELEVATOR, cls, 'fillSlot2', '(0,0)')
            assignment = fake.set_field(ELEVATOR, cls, field, f'({DESTINATION})')
            if args.clear_first:
                self.send(clear)
                await self.w.drain()
                await asyncio.sleep(0.5)
                self.send(assignment)
            else:
                self.send(assignment)
                self.send(clear)

        async def add_interest(self, ctx, handle, parent, zone):
            if (parent, zone) == (fake.DISTRICT_ID, origin):
                header = struct.pack('<IIIH', ELEVATOR, parent, zone, cls.getNumber())
                payload = header + fake.required_blob(cls, False, fields)
                self.send(fake.msg(fake.CLIENT_ENTER_OBJECT_REQUIRED, payload))
                self.send(fake.set_field(ELEVATOR, cls, 'setState', '("waitEmpty",0)'))
            if (parent, zone) == (fake.DISTRICT_ID, DESTINATION):
                visits.append(toon.zone)
                for message in scene:
                    self.send(message)
            await super().add_interest(ctx, handle, parent, zone)

    async def connect(reader, writer):
        await Fixture(reader, writer, argparse.Namespace(clerks='')).run()

    async with await asyncio.start_server(connect, '127.0.0.1', 0) as server:
        port = server.sockets[0].getsockname()[1]
        env = dict(os.environ, TT_HOST='127.0.0.1', TT_PORT=str(port), TT_TOKEN=TOKEN,
                   NEW3DS='', STEREO='', TT_OFFLINE='', AUTOTEST_FROM='', AUTOTEST_UNTIL='', AUTOTEST_FE='',
                   AUTOTEST_ONLY='idle,book: disguise,' + steps, AUTOTEST_EXTRA='' if args.capture else 'shots off')
        proc = await asyncio.create_subprocess_exec(
            'bash', 'tools/dev/azahar_test.sh', str(args.app.resolve()), str(args.seconds),
            str(args.out.resolve()), env=env, cwd=ROOT)
        if await proc.wait():
            raise SystemExit('Azahar runner failed')

    log = (args.out / 'log.txt').read_text(errors='replace')
    if visits != [origin, DESTINATION]:
        raise SystemExit(f'Expected one boarding and one arrival, got {visits}')
    for required in ('boot: Old 3DS', f'elevator: riding to zone {DESTINATION}', f'net: now in zone {DESTINATION}'):
        if log.count(required) != 1:
            raise SystemExit(f'Expected exactly one occurrence of {required}')
    if 'net: PARSE' in log or 'net: ejected' in log:
        raise SystemExit('Check the client log for parsing errors or ejection')
    if scene:
        expected = ['parent 1'] + (['avatarEnter'] if args.route in BOSSES else []) + ['parent 2', 'pose']
        if events != expected:
            raise SystemExit(f'Expected {expected}, got {events}')
        print('Entrance order:', events)
    print(f'{name} boarding and arrival PASS')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('app', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('--route', choices=RIDES, default='vp')
    parser.add_argument('--ready', action='store_true', help='verify render restoration before movement')
    parser.add_argument('--clear-first', action='store_true', help='send the seat clear before the assignment')
    parser.add_argument('--seconds', type=int, default=120)
    parser.add_argument('--capture', action='store_true', help='include the level 50 disguise page and boarding shots')
    if not sys.platform.startswith('linux'):
        parser.error('The isolated loopback configuration requires Linux')
    options = parser.parse_args()
    if options.ready and options.route in ('cj', 'ceo'):
        parser.error('CJ and CEO keep the render parent during travel')
    asyncio.run(run(options))
