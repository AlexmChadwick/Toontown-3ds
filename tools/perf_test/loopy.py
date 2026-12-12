"""Loopback Old Azahar check: partial laff and a walker only in a neighbouring cell.

Use the same lock, TT_DATA, TT_ETC and TMPDIR as four_cogs.py. This is not stock AI.
"""
import argparse
import asyncio
import os
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/nettest'))
import fake_server as fake

TOKEN = 'local-loopy'


class Toon(fake.Avatar):
    def required(self, owner_view):
        return fake.required_blob(fake.TOON, owner_view, {
            'setName': '("Test Toon")', 'setDNAString': f'({fake.dna_hex(self.dna)})',
            'setTutorialAck': '(1)', 'setHp': '(27)', 'setMaxHp': '(42)'})


class Fixture(fake.ClientConn):
    sent = False

    async def add_interest(self, ctx, handle, parent, zone):
        if (parent, zone) != (fake.DISTRICT_ID, fake.TTC):
            return await super().add_interest(ctx, handle, parent, zone)
        # Empty playground, so no prior planner or suit can satisfy this test.
        self.interests[handle] = (parent, zone)
        self.send(fake.msg(fake.CLIENT_DONE_INTEREST_RESP, struct.pack('<IH', ctx, handle)))

    def generate(self, name, obj, zone, **fields):
        cls = fake.CLS[name]
        header = struct.pack('<IIIH', obj, fake.DISTRICT_ID, zone, cls.getNumber())
        self.send(fake.msg(fake.CLIENT_ENTER_OBJECT_REQUIRED, header + fake.required_blob(cls, False, fields)))

    async def handle(self, body):
        if not self.hello or struct.unpack_from('<H', body)[0] != 201:  # CLIENT_ADD_INTEREST_MULTIPLE
            return await super().handle(body)
        ctx, handle, parent, count = struct.unpack_from('<IHIH', body, 2)
        zones = struct.unpack_from(f'<{count}I', body, 14)
        fake.log(f'Loopy interest: {zones}')
        if parent != fake.DISTRICT_ID or not self.avatar:
            return await self.eject(113, 'unexpected Loopy interest')
        self.interests[handle] = (parent, zones)
        if not self.sent and 2200 in zones and 2225 in zones:
            self.sent = True
            self.generate('DistributedSuitPlanner', fake.PLANNER_ID, 2200, setZoneId='(2200)')
            dna = fake.dna_hex(b'sf\0\0c')
            self.generate('DistributedSuit', fake.SUIT_ID, 2225, setDNAString=f'({dna})',
                          setLevelDist='(1)', setHP='(12)', setSPDoId=f'({fake.PLANNER_ID})',
                          setPathEndpoints='(351, 358, 2, 300)',
                          setPathPosition=f'(0, {fake.net_time16()})', setPathState='(1)')
        self.send(fake.msg(fake.CLIENT_DONE_INTEREST_RESP, struct.pack('<IH', ctx, handle)))


def check_playground(log):
    # A disconnected or offline trip never exercises sendAnimState on the cover frame.
    for error in ('PANIC:', 'load: failed', 'net: PARSE', 'net: ejected', 'reconnect wait'):
        if error in log:
            raise ValueError(error)
    markers = ['boot: Old 3DS', 'laff 27/42', 'net: in zone 2000 of district']
    for cell, action in ((2226, 'touch'), (2301, 'pad')):
        markers.extend((f'net: now in zone {cell}', f'transition: tunnel in complete in zone {cell}',
                        f'travel: Playground {action}'))
        if action == 'pad':
            markers.append('padnav: tab_map activate 100')
        markers.extend((f'map: playground from {cell} -> 2000',
                        'transition: teleport out start -> zone 2000', 'load: cover zone 2000',
                        f'net: changing zone {cell} -> 2000', 'net: now in zone 2000',
                        'transition: teleport in complete in zone 2000'))
    markers.append('autotest: finished')
    for marker in markers:
        _, found, log = log.partition(marker)
        if not found:
            raise ValueError(f'missing or out of order: {marker}')
    print('Old 3DS loopback passed both street returns to TTC using touch and pad')


async def run(out, playground=False):
    fake.world.accounts[TOKEN] = [Toon(100000100, 'Test Toon', fake.WALKER_DNA)]

    async def connect(reader, writer):
        await Fixture(reader, writer, argparse.Namespace(clerks='', estate=False)).run()

    async with await asyncio.start_server(connect, '127.0.0.1', 0) as server:
        env = dict(os.environ, TT_HOST='127.0.0.1', TT_PORT=str(server.sockets[0].getsockname()[1]),
                   TT_TOKEN=TOKEN, TT_OFFLINE='', NEW3DS='', STEREO='', AUTOTEST_ONLY='travel:',
                   AUTOTEST_FROM='travel: map', AUTOTEST_UNTIL='travel: approach tb42', AUTOTEST_EXTRA='')
        if playground:
            env.update(AUTOTEST_ONLY='travel: map,travel: approach linktunnel_tt_,travel: Loopy Lane,'
                       'travel: Playground,travel: Punchline Place,travel: focus',
                       AUTOTEST_UNTIL='', AUTOTEST_EXTRA='shots off')
        proc = await asyncio.create_subprocess_exec(
            'bash', 'tools/dev/azahar_test.sh', str(ROOT / 'toontown3ds.3dsx'), '105' if playground else '38', str(out),
            cwd=ROOT, env=env)
        if await proc.wait():
            raise SystemExit('Azahar runner failed')
    log = (out / 'log.txt').read_text()
    if playground:
        return check_playground(log)
    for marker in ('boot: Old 3DS', 'laff 27/42', 'transition: tunnel in complete in zone 2226',
                   'net: street cell 2226 (9 zones in interest)', 'suitC_low.ttm:', 'head_f.ttm:',
                   'suits: street 2200 graph:', f'suits: cog {fake.SUIT_ID}: path 351 -> 358:',
                   'shot_travel_loopy_top.bin ok', 'autotest: finished'):
        if marker not in log:
            raise SystemExit(f'missing: {marker}')
    if 'net: PARSE' in log or 'net: ejected' in log:
        raise SystemExit('client protocol error')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('out', type=Path)
    parser.add_argument('--playground', action='store_true', help='return online from both streets by touch and pad')
    args = parser.parse_args()
    asyncio.run(run(args.out.resolve(), args.playground))
