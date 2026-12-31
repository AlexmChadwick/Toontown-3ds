"""Execute the pinned boss generateSuits methods through the real dev patch."""
import ast
import functools
import importlib.util
import os
import random
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('ai_dev', ROOT / 'tools/server/ai_dev.py')
assert spec and spec.loader
dev = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dev)
upstream = next(path / 'open-toontown/toontown/suit' for path in (ROOT / 'ref', ROOT / 'ref/ref')
                if (path / 'open-toontown/toontown/suit').is_dir())

class Harness:
    nerfed = False

    def __init__(self):
        self.reserves = []

    def invokeSuitPlanner(self, *args):
        # CFO merges two planners, one for Cogs and one for Skelecogs.
        reserve = SimpleNamespace(currHP=700, maxHP=700, requestDelete=Mock())
        self.reserves.append(reserve)
        return {'activeSuits': [SimpleNamespace(currHP=500, maxHP=500)],
                'reserveSuits': [(reserve, 100)]}

    def generateDinerSuits(self):
        return self.invokeSuitPlanner()

expected = {
    'toontown.suit.DistributedSellbotBossAI',
    'toontown.suit.DistributedCashbotBossAI',
    'toontown.suit.DistributedLawbotBossAI',
    'toontown.suit.DistributedBossbotBossAI',
}
assert dev._BOSS_GENERATORS == expected, dev._BOSS_GENERATORS ^ expected

for weak in ('0', '1'):
    os.environ['AI_DEV_WEAK_COGS'] = weak
    for name in sorted(expected):
        short = name.rsplit('.', 1)[1]
        tree = ast.parse((upstream / (short + '.py')).read_text())
        cls = next(node for node in tree.body if isinstance(node, ast.ClassDef))
        method = next(node for node in cls.body if isinstance(node, ast.FunctionDef) and node.name == 'generateSuits')
        namespace = {'random': random, 'functools': functools, 'cmp': lambda a,b: (a>b)-(a<b),
                     'SuitBuildingGlobals': SimpleNamespace(SuitBuildingInfo=[None]*20),
                     'simbase': SimpleNamespace(config=SimpleNamespace(GetBool=lambda *args: False))}
        code = compile(ast.Module(body=[method], type_ignores=[]), str(upstream / (short + '.py')), 'exec')
        exec(code, namespace)  # noqa: S102 - run only the pinned generateSuits method in the test harness
        boss_type = type(short, (Harness,), {'generateSuits': namespace['generateSuits']})
        dev._patch(name, SimpleNamespace(**{short: boss_type}))
        for round_number in (1, 2, 3):
            boss = boss_type()
            result = boss.generateSuits(round_number)
            suits = result['activeSuits']
            assert suits and boss.reserves
            if weak == '1':
                assert all(suit.currHP == suit.maxHP == 1 for suit in suits)
                assert not result['reserveSuits']
                for reserve in boss.reserves:
                    reserve.requestDelete.assert_called_once_with()
            else:
                assert all(suit.currHP == suit.maxHP == 500 for suit in suits)
                assert result['reserveSuits'] == [(reserve, 100) for reserve in boss.reserves]
                for reserve in boss.reserves:
                    assert reserve.currHP == reserve.maxHP == 700
                    reserve.requestDelete.assert_not_called()
        print(short, 'weak' if weak == '1' else 'normal', 'PASS')
print('real boss generators: active HP, reserve deletion and opt-out PASS')
