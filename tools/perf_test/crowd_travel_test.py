"""Offline tests. Run .venv/bin/python -I -B tools/perf_test/crowd_travel_test.py."""
from __future__ import annotations

import io
import re
import struct
import sys
import unittest
from contextlib import redirect_stdout
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import crowd_travel as travel
from loopy import Fixture, fake


def capture(hq=False, target=60):
    lines = ['boot: Old 3DS, romfs 00000000', 'boot: game data bundled', 'audio: DSP memory mapped',
             f'display: {target} fps target', 'autotest: start world script (30 steps)', 'stereo: enabled (slider 0.00)',
             'net: playing as 100000100 "Test Toon" laff 27/42', 'net: in zone 2000 of district 1 with 48 toons']
    lines = ['[0] ' + line for line in lines]
    tick = 0

    def step(label):
        lines.append(f"[{tick * 1000}] autotest: step {tick} '{label}'")

    def sample(label, windows, remote):
        nonlocal tick
        for _ in range(windows):
            tick += 1
            pace = 'late 2 longest 70' if tick == 1 else f'late 0 longest {60 // target}'
            lines.extend([(f'[{tick * 1000}] pacing: [{label}] target {target} starts {target} {pace} '
                          f'vblanks window {tick} elapsed 1000 ms ticks 268111856'),
                          (f'[{tick * 1000}] stats: [{label}] fps {target}.0 cpu 4.00 gpu 1.00 cmdbuf 15% skipped 0 draws 100 '
                          f'tris 12500 uniforms 23 texbinds 12 vbo 34 window {tick}'),
                          (f'[{tick * 1000}] stats: [{label}] heap 8000K linfree 8000K vramfree 4000K toons 0 remote {remote} '
                          f'pos 0.0,0.0,0.0 h 0 window {tick}')])

    def cross(kind, zone):
        events = [f'transition: {kind} out start -> zone {zone}', f'load: cover zone {zone}',
                  f'net: now in zone {zone}', f'transition: {kind} in complete in zone {zone}']
        if kind != 'teleport':
            events[0] += (' (doId 123, start: -1.00, 2.00)' if kind == 'door'
                          else ' (start: -1.00, 2.00, dur: 1.00)')
            events[3] += ' (pos: -1.00, 2.00, 0.00, h: 90.0)'
        lines.extend(f'[{tick * 1000}] {event}' for event in events)

    for label in travel.MOTION:
        step(label)
        sample(label, 3, 48)
    for lane, zone, control in [('Loopy Lane', 2226, 'touch'), ('Punchline Place', 2301, 'pad')]:
        label = 'travel: ' + lane
        step(label)
        cross('tunnel', zone)
        sample(label, 11, 0)
        if hq and zone == 2226:
            for side, zone in zip(travel.DOORS, (2742, 2200, 2742, 2200)):
                step('travel: ' + side)
                cross('door', zone)
                sample('travel: ' + side, 7, 0)
        label = 'travel: Playground ' + control
        step(label)
        if control == 'pad':
            lines.append(f'[{tick * 1000}] padnav: tab_map activate 100')
        lines.append(f'[{tick * 1000}] map: playground from {zone} -> 2000')
        cross('teleport', 2000)
        sample(label, 8, 48)
    return '\n'.join(lines + [(f'[{tick * 1000 + 500}] autotest: finished windows {tick} '
                             f'starts {tick * target} late 2 ticks {tick * 268111856}')])


class Route(unittest.TestCase):
    def check(self, text, **options):
        with redirect_stdout(io.StringIO()):
            return travel.check(text, **options)

    def test_counts(self):
        self.assertEqual(self.check(capture()), 3480)
        self.assertEqual(self.check(capture(True), hq=True), 5160)
        self.assertEqual(self.check(capture(target=30), target=30), 1740)

    def test_sample_clock(self):
        for target in (30, 60):
            for hq in (False, True):
                log = capture(hq, target)
                options = {'hq': hq, 'target': target}
                shifted = re.sub(r'^\[(\d+)\]', lambda m: f'[{int(m[1]) + (5000 if int(m[1]) >= 20000 else 0)}]',
                                 log, flags=re.MULTILINE)
                self.assertEqual(self.check(shifted, **options), self.check(log, **options))
                for old, new in [('window 20 elapsed 1000', 'window 20 elapsed 1800'),
                                 (f'fps {target}.0', f'fps {target - 1}.9')]:
                    with self.subTest(target=target, hq=hq, field=old), self.assertRaises(ValueError):
                        self.check(log.replace(old, new, 1), **options)

    def test_routes(self):
        with self.assertRaises(ValueError):
            self.check(capture(True))
        with self.assertRaises(ValueError):
            self.check(capture(), hq=True)
        for extended in (False, True):
            selected = tuple(travel.selection(extended).split(','))
            self.assertTrue(all(s.startswith(selected) for s in travel.STREETS))
            self.assertEqual('travel: inside front'.startswith(selected), extended)
            self.assertEqual('stride: run'.startswith(selected), not extended)

    def test_route_records(self):
        for target in (30, 60):
            for hq in (False, True):
                log = capture(hq, target)
                options = {'hq': hq, 'target': target}
                count = self.check(log, **options)
                for marker in ('net: now in zone 2226', 'padnav: tab_map activate 100',
                               'map: playground from 2301 -> 2000', 'net: in zone 2000 of district 1 with 48 toons',
                               'transition: teleport in complete in zone 2000', 'autotest: step 21 \'travel: Loopy Lane\''):
                    line = next(x for x in log.splitlines() if x.endswith(marker))
                    for bad in (line.replace(marker, f'net: district 1 "{marker}"'), marker, line + '.5'):
                        with self.subTest(bad=bad, **options), self.assertRaises(ValueError):
                            self.check(log.replace(line, bad, 1), **options)
                before = '[2000] pacing:'
                for quote in ('prof: late example', 'toons 0 remote 0 pos x', 'cmdbuf 1% skipped 1 x',
                              'shot: image', 'net: ejected', 'net: now in zone 2226'):
                    extra = f'[2000] net: district 1 "{quote}"\n'
                    self.assertEqual(self.check(log.replace(before, extra + before), **options), count)
                for old, bad in ((before, '[2000] prof: late 2 vblanks\n' + before),
                                 (before, '[1000]] stats: bad\n' + before),
                                 ('cpu 4.00', 'cpu 4.0'), ('gpu 1.00', 'gpu ' + '9' * 41 + '.00'),
                                 ('dur: 1.00)', 'dur: 1.00) extra')):
                    with self.subTest(bad=bad, **options), self.assertRaises(ValueError):
                        self.check(log.replace(old, bad, 1), **options)

    def test_occupancy_records(self):
        join = 'net: in zone 2000 of district 1 with 48 toons'
        for hq in (False, True):
            log = re.sub(r'^\[[0-9]+\]', '[0]', capture(hq), flags=re.MULTILINE)
            count = self.check(log, hq=hq)
            # Keep the real join so a parser silently dropping bad records cannot pass.
            for extra in (join, '[0] ' + join, '[1] ' + join, '[0] ' + join + ' extra',
                          '[0] ' + join.replace('48', '-1'), '[0] ' + join.replace('48', '2147483648'),
                          '[0] ' + join.replace('district 1', 'district 4294967296')):
                with self.subTest(hq=hq, extra=extra), self.assertRaises(ValueError):
                    self.check(log.replace(join, join + '\n' + extra), hq=hq)
            quoted = f'[0] net: district 1 "{join}"'
            self.assertEqual(self.check(log.replace(join, join + '\n' + quoted), hq=hq), count)
            # Check both ends of every stable interval, including repeated HQ visits.
            rows = log.splitlines(True)
            for i, line in enumerate(rows):
                if 'transition:' not in line:
                    continue
                adjacent = rows[i+1:] if 'in complete' in line else reversed(rows[:i])
                memory = next(row for row in adjacent if ' remote ' in row)
                wrong = 'remote 0' if 'remote 48' in memory else 'remote 48'
                changed = re.sub(r'remote [0-9]+', wrong, memory)
                with self.subTest(hq=hq, crossing=i), self.assertRaisesRegex(ValueError, 'remote slots'):
                    self.check(log.replace(memory, changed), hq=hq)

    def test_bad_runs(self):
        original = capture(True)
        for old, new in [
                ('late 0 longest 1', 'late 1 longest 2'),
                ('[3000] pacing:', '[1999] pacing:'),
                ('starts 60', 'starts 0'), ('skipped 0', 'skipped 1'),
                ('remote 48', 'remote 47'), ('remote 0', 'remote 48'),
                ('from 2200', 'from 2226'), ('padnav:', 'missing:'),
                ('door in complete', 'door in pending'), ('inside back', 'inside front'),
                ('net: now in zone 2200', 'net: now in zone 2742'),
                ('teleport in complete', 'teleport in pending'),
                ('slider 0.00', 'slider 0.50'), ('Old 3DS', 'New 3DS'),
                ('[87500] autotest: finished', 'prof: late 2 vblanks\n[87500] autotest: finished'),
                ('autotest: finished', 'autotest: TIMEOUT')]:
            self.assertIn(old, original)
            with self.subTest(old=old), self.assertRaises(ValueError):
                self.check(original.replace(old, new, 1), hq=True)
        # Remove an entire trio of diagnostics so the remaining pairs are
        # still well-formed, including an idle that could hide a real miss.
        for timestamp in (1000, 5000, 87000):
            start = original.index(f'[{timestamp}] pacing:')
            with self.subTest(timestamp=timestamp), self.assertRaises(ValueError):
                self.check(original[:start] + original[start:].split('\n', 3)[3], hq=True)
        for extra in [original, 'PANIC:', 'net: ejected', 'net: PARSE', 'reconnect wait',
                      'shot: image', 'load: failed', 'display: 60 fps target']:
            with self.subTest(extra=extra[:20]), self.assertRaises(ValueError):
                self.check(original + '\n' + extra, hq=True)


class Writer:
    closed = False
    stop_at: int | None = None

    def __init__(self):
        self.messages = []

    def get_extra_info(self, name):
        return None

    def is_closing(self):
        return self.closed

    def close(self):
        self.closed = True

    def write(self, data):
        if self.closed:
            raise AssertionError('write after close')
        self.messages.append(data)
        if len(self.messages) == self.stop_at:
            self.close()


class Broadcast(unittest.IsolatedAsyncioTestCase):
    async def test_population_and_teardown(self):
        writer = Writer()
        client = travel.crowd_class(Fixture, fake)(None, writer)
        self.addCleanup(client.close)
        for visit in range(1, 4):
            writer.messages.clear()
            await client.add_interest(visit, 7, fake.DISTRICT_ID, fake.TTC)
            self.assertEqual(len(writer.messages), 49)
            for i, data in enumerate(writer.messages[:48]):
                self.assertEqual(struct.unpack_from('<HHIIIH', data),
                                 (len(data) - 2, fake.CLIENT_ENTER_OBJECT_REQUIRED_OTHER,
                                  travel.FIRST + i, fake.DISTRICT_ID, fake.TTC, fake.TOON.getNumber()))
            self.assertEqual(writer.messages[-1][2:], fake.msg(fake.CLIENT_DONE_INTEREST_RESP,
                                                              struct.pack('<IH', visit, 7)))
            client.timer.cancel()
            client.update(7, visit - 1)  # stale timer with a reused handle
            client.update(7, visit)
            self.assertEqual(len(writer.messages), 97)
            field = fake.TOON.getFieldByName('setSmPosHpr')
            for i, data in enumerate(writer.messages[49:]):
                self.assertEqual(struct.unpack_from('<HHIH', data),
                                 (len(data) - 2, fake.CLIENT_OBJECT_SET_FIELD, travel.FIRST + i, field.getNumber()))
                self.assertTrue(fake.unpack_ok(field, data[10:]))
            client.interests.clear()
            client.update(7, visit)
            self.assertEqual(len(writer.messages), 97)
        self.assertEqual(client.updates, [1, 1, 1])
        writer.stop_at = len(writer.messages) + 12
        client.interests[7] = (fake.DISTRICT_ID, fake.TTC)
        client.update(7, 3)
        self.assertTrue(writer.closed)
        self.assertEqual(client.updates, [1, 1, 1])
        client.update(7, 3)
        client.close()
        self.assertTrue(client.timer.cancelled())


if __name__ == '__main__':
    unittest.main()
