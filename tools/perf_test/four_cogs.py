"""Run a loopback-only, four-Cog WaitForInput workload in headless Azahar.

Use the same external build lock as azahar_test.sh. Set TT_ETC, TT_DATA and
TMPDIR. This exercises the real client battle renderer, not stock AI or movies.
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

BATTLE = 200000030
TOKEN = 'local-four-cogs'


def generate(name, obj, **fields):
    cls = fake.CLS[name]
    header = struct.pack('<IIIH', obj, fake.DISTRICT_ID, fake.TTC, cls.getNumber())
    return fake.msg(fake.CLIENT_ENTER_OBJECT_REQUIRED, header + fake.required_blob(cls, False, fields))


class Toon(fake.Avatar):
    def required(self, owner_view):
        return fake.required_blob(fake.TOON, owner_view, {
            'setName': '("Test Toon")', 'setDNAString': f'({fake.dna_hex(self.dna)})',
            'setTutorialAck': '(1)', 'setHp': '(15)', 'setMaxHp': '(15)'})


class Fixture(fake.ClientConn):
    async def handle_field(self, doId, fnum, data):
        if doId != BATTLE or not self.avatar:
            return await super().handle_field(doId, fnum, data)
        field = fake.CLS['DistributedBattle'].getFieldByIndex(fnum)
        if not field or not field.isClsend() or not fake.unpack_ok(field, data):
            return await self.eject(113, 'invalid fixture battle update')
        fake.log(f'fixture: {field.getName()} (holding input state)')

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
        members = f'({suits}, "", "", "0123", "", "9999", [{self.avatar.doId}], "", "", "0", "", {now})'
        self.send(generate('DistributedBattle', BATTLE, setZoneId='(2000)', setPosition='(0, 0, 4)',
                           setInitialSuitPos='(0, 8, 4)', setMembers=members,
                           setState=f'("WaitForInput", {now})'))
        self.send(fake.set_field(self.avatar.doId, fake.TOON, 'setBattleId', f'({BATTLE})'))
        fake.log(f'fixture: input round {BATTLE}, suits {suits}')


async def run(args):
    fake.world.accounts[TOKEN] = [Toon(100000100, 'Test Toon', fake.WALKER_DNA)]

    async def connect(reader, writer):
        await Fixture(reader, writer, argparse.Namespace(clerks='')).run()

    # Let the OS reserve a private ephemeral port for this one process.
    async with await asyncio.start_server(connect, '127.0.0.1', 0) as server:
        port = server.sockets[0].getsockname()[1]
        step = 'idle,run forward' if args.capture else 'battle: sound'
        env = dict(os.environ, TT_HOST='127.0.0.1', TT_PORT=str(port), TT_TOKEN=TOKEN,
                   TT_OFFLINE='', NEW3DS='', STEREO='', AUTOTEST_ONLY=step,
                   AUTOTEST_EXTRA='battle hold 60' + ('' if args.capture else ';shots off'))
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
    if 'battle: left' in log or 'net: PARSE' in log:
        raise SystemExit('battle lost or packet rejected')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('app', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('--seconds', type=int, default=66)
    parser.add_argument('--capture', action='store_true')
    asyncio.run(run(parser.parse_args()))
