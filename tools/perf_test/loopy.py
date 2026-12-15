"""Loopback Azahar check: partial laff and a walker only in a neighbouring cell.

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
# All takeable blocks in the shipped 2200 and 2300 TSB2 files.
BLOCKS = {
    2200: (1, 4, 5, 8, 11, 12, 13, 14, 16, 17, 20, 25, 27, 28, 29, 30, 31, 32, 33, 34, 35, 39, 40, 41, 43, 44, 47, 48),
    2300: (1, 2, 3, 4, 5, 9, 14, 18, 21, 22, 23, 24, 29, 30, 31, 33, 34, 36, 37, 39, 41),
}


class Toon(fake.Avatar):
    def required(self, owner_view):
        return fake.required_blob(fake.TOON, owner_view, {
            'setName': '("Test Toon")', 'setDNAString': f'({fake.dna_hex(self.dna)})',
            'setTutorialAck': '(1)', 'setHp': '(27)', 'setMaxHp': '(42)'})


class Fixture(fake.ClientConn):
    sent = False
    occupied = False
    turnover = False
    packed = False
    last_branch = 0

    def takeover(self, branch, block, state, track='s'):
        cls = fake.CLS['DistributedBuilding']
        obj = 300000000 + branch + block
        header = struct.pack('<IIIH', obj, fake.DISTRICT_ID, branch, cls.getNumber())
        required = fake.required_blob(cls, False, {
            'setBlock': f'({block}, {branch + 500 + block})', 'setSuitData': f'({ord(track)}, 1, 1)'})
        other = fake.other_blob(cls, [('setState', f'("{state}", {fake.net_time16()})')])
        self.send(fake.msg(fake.CLIENT_ENTER_OBJECT_REQUIRED_OTHER, header + required + other))

    def change_owner(self, branch, block, state):
        if self.closed or self.last_branch != branch:
            return
        self.send(fake.set_field(300000000 + branch + block, fake.CLS['DistributedBuilding'],
                                 'setState', f'("{state}", {fake.net_time16()})'))

    async def add_interest(self, ctx, handle, parent, zone):
        if (parent, zone) != (fake.DISTRICT_ID, fake.TTC):
            return await super().add_interest(ctx, handle, parent, zone)
        # Empty playground, so no prior planner or suit can satisfy this test.
        self.last_branch = 0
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
        # Same block mix observed on a local district. Send it once at
        # street entry, before the next cell widens the interest.
        if self.occupied and zones and zones[0] != self.last_branch:
            self.last_branch = zones[0]
            if self.packed:
                for i, block in enumerate(BLOCKS.get(zones[0], ())):
                    state = 'cogdo' if i % 5 == 4 else 'suit'
                    self.takeover(zones[0], block, state, 'clms'[i % 4])
            elif zones[0] == 2200:
                self.takeover(2200, 41, 'cogdo')
            elif zones[0] == 2300:
                for block in (3, 37):
                    self.takeover(2300, block, 'suit')
            if self.turnover and zones[0] in (2200, 2300):
                # After the initial reveal, change one owner, revert to Toon,
                # then restore the original owner. Block 37 stays occupied.
                # Run at normal emulation speed, without fast-forward.
                loopy = zones[0] == 2200
                block = 41 if loopy else 3
                loop = asyncio.get_running_loop()
                for delay, state in ((5, 'suit' if loopy else 'cogdo'), (6.5, 'toon'),
                                     (7.5, 'cogdo' if loopy else 'suit')):
                    loop.call_later(delay, self.change_owner, zones[0], block, state)
        if not self.sent and 2200 in zones and 2225 in zones:
            self.sent = True
            self.generate('DistributedSuitPlanner', fake.PLANNER_ID, 2200, setZoneId='(2200)')
            dna = fake.dna_hex(b'sf\0\0c')
            self.generate('DistributedSuit', fake.SUIT_ID, 2225, setDNAString=f'({dna})',
                          setLevelDist='(1)', setHP='(12)', setSPDoId=f'({fake.PLANNER_ID})',
                          setPathEndpoints='(351, 358, 2, 300)',
                          setPathPosition=f'(0, {fake.net_time16()})', setPathState='(1)')
        self.send(fake.msg(fake.CLIENT_DONE_INTEREST_RESP, struct.pack('<IH', ctx, handle)))


def check_playground(log, hardware="Old"):
    # A disconnected or offline trip never exercises sendAnimState on the cover frame.
    for error in ('PANIC:', 'load: failed', 'net: PARSE', 'net: ejected', 'reconnect wait'):
        if error in log:
            raise ValueError(error)
    markers = [f'boot: {hardware} 3DS,', 'laff 27/42', 'net: in zone 2000 of district']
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
    print(f'{hardware} 3DS loopback passed both street returns to TTC using touch and pad')


def check_occupied(log, packed=False):
    full_log = log
    # Every required piece exactly once per street, before the loading card drops.
    # Checking names anywhere in the full log would also accept late publication.
    for zone, cell, count in ((2200, 2226, 1), (2300, 2301, 2)):
        _, start, street = log.partition(f'load: cover zone {cell}')
        street, end, log = street.partition(f'load: zone {cell} stream')
        if not start or not end:
            raise ValueError(f'missing loading interval for {cell}')
        pieces = ['suit_door', f'{zone}_cogsign']
        if packed:
            count = len(BLOCKS[zone])
            pieces.extend(f'{stem}_{dept}' for stem in ('suit_landmark', 'cog_icon') for dept in 'clms')
            pieces.extend(('elevator_cab', 'elevator_left-door', 'elevator_right-door'))
            pieces.extend(f'elevator_floor_light_{i}' for i in range(1, 6))
            for block in BLOCKS[zone]:
                if street.count(f'net: building {300000000 + zone + block} block {block} state ') != 1:
                    raise ValueError(f'expected one delivery of block {block}')
        elif zone == 2200:
            pieces.extend(f'cogdo_wall_{w}' for w in (0, 3, 4, 7, 8, 9))
        else:
            pieces.extend(('suit_landmark_s', 'cog_icon_s', 'elevator_cab',
                           'elevator_left-door', 'elevator_right-door'))
            pieces.extend(f'elevator_floor_light_{i}' for i in range(1, 6))
            pieces.extend(f'suit_wall_{w}' for w in range(10))
        for piece in pieces:
            if street.count(f'/{piece}.ttm:') != 1:
                raise ValueError(f'{cell} did not load {piece} once before reveal')
        if f'cog buildings: {count} Cog-owned blocks hidden on zone {zone}' not in street:
            raise ValueError(f'{cell} did not replace the expected buildings')
    for error in ('cog buildings: cannot load', 'assets: batch failed', 'model: failed to load',
                  'net: no free slot for building', 'cog buildings: finishing delayed models'):
        if error in full_log:
            raise ValueError(error)
    print('Occupied street models loaded for both street types')


def check_turnover(log):
    for zone, cell, block, other, piece in ((2200, 2226, 41, 0, 'suit_landmark_s'), (2300, 2301, 3, 1, 'cogdo_wall_')):
        _, start, street = log.partition(f'load: zone {cell} stream')
        street, end, log = street.partition('load: cover zone 2000')
        if not start or not end:
            raise ValueError(f'missing live interval for {cell}')
        counts = [int(line.split('cog buildings: ')[1].split()[0]) for line in street.splitlines()
                  if f'Cog-owned blocks hidden on zone {zone}' in line]
        if counts != [other, other + 1]:
            raise ValueError(f'unexpected ownership changes on {cell}: {counts}')
        changed = f'cog buildings: replaced exterior on block {block} without changing mask'
        if changed not in street or f'/{piece}' not in street.partition(changed)[0] or 'finishing delayed models' in street:
            raise ValueError(f'failed live building swap on {cell}')
    print('Both streets restored their original owners after live takeovers')


async def run(out, playground=False, occupied=False, turnover=False, packed=False):
    fake.world.accounts[TOKEN] = [Toon(100000100, 'Test Toon', fake.WALKER_DNA)]

    async def connect(reader, writer):
        client = Fixture(reader, writer, argparse.Namespace(clerks='', estate=False))
        client.occupied = occupied
        client.turnover = turnover
        client.packed = packed
        await client.run()

    new = playground and os.environ.get('NEW3DS')
    async with await asyncio.start_server(connect, '127.0.0.1', 0) as server:
        env = dict(os.environ, TT_HOST='127.0.0.1', TT_PORT=str(server.sockets[0].getsockname()[1]),
                   TT_TOKEN=TOKEN, TT_OFFLINE='', NEW3DS='1' if new else '', STEREO='', AUTOTEST_ONLY='travel:',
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
    if occupied:
        check_occupied(log, packed)
    if turnover:
        check_turnover(log)
    if playground:
        return check_playground(log, 'New' if new else 'Old')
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
    parser.add_argument('--occupied', action='store_true', help='include a Field Office and two Cog buildings on the return route')
    variants = parser.add_mutually_exclusive_group()
    variants.add_argument('--turnover', action='store_true', help='also swap building owners while on each street')
    variants.add_argument('--packed', action='store_true', help='occupy every block using all four departments')
    args = parser.parse_args()
    occupied = args.occupied or args.turnover or args.packed
    asyncio.run(run(args.out.resolve(), args.playground or occupied, occupied, args.turnover, args.packed))
