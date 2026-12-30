"""Replay one targeted HQ ride in Old 3DS Azahar on Linux, without a live AI.

Use a full SD bake and a local .3dsx. Set TT_ETC to the pinned DC directory
and TT_DATA to the absolute data path when running outside the main checkout.
The fixture stops at the destination interest. It does not generate a battle.
"""
import argparse
import asyncio
import os
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/nettest'))
import fake_server as fake

ELEVATOR = 200000331
DESTINATION = 61001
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


async def run(args: argparse.Namespace) -> None:
    origin, name, field, steps, fields = RIDES[args.route]
    cls = fake.CLS[name]
    toon = MaxToon(100000100, 'Test Toon', fake.WALKER_DNA)
    fake.world.accounts[TOKEN] = [toon]
    visits: list[int] = []

    class Fixture(fake.ClientConn):
        async def handle_field(self, doId, fnum, data):
            if doId != ELEVATOR:
                return await super().handle_field(doId, fnum, data)
            request = cls.getFieldByIndex(fnum)
            if (not request or not request.isClsend() or request.getName() != 'requestBoard'
                    or not fake.unpack_ok(request, data) or self.avatar is not toon or toon.zone != origin):
                return await self.eject(113, 'Unexpected elevator request')
            visits.append(origin)
            # One TCP write, three distinct Astron frames. Match clearFullNow.
            batch = bytearray()
            for action, value in (('fillSlot2', f'({toon.doId},0)'), (field, f'({DESTINATION})'),
                                  ('fillSlot2', '(0,0)')):
                msg = fake.set_field(ELEVATOR, cls, action, value)
                batch.extend(struct.pack('<H', len(msg)) + msg)
            self.w.write(batch)

        async def add_interest(self, ctx, handle, parent, zone):
            if (parent, zone) == (fake.DISTRICT_ID, origin):
                header = struct.pack('<IIIH', ELEVATOR, parent, zone, cls.getNumber())
                payload = header + fake.required_blob(cls, False, fields)
                self.send(fake.msg(fake.CLIENT_ENTER_OBJECT_REQUIRED, payload))
                self.send(fake.set_field(ELEVATOR, cls, 'setState', '("waitEmpty",0)'))
            if (parent, zone) == (fake.DISTRICT_ID, DESTINATION):
                visits.append(toon.zone)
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
    print(f'{name} boarding and arrival PASS')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('app', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('--route', choices=RIDES, default='vp')
    parser.add_argument('--seconds', type=int, default=120)
    parser.add_argument('--capture', action='store_true', help='include the level 50 disguise page and boarding shots')
    if not sys.platform.startswith('linux'):
        parser.error('The isolated loopback configuration requires Linux')
    asyncio.run(run(parser.parse_args()))
