"""Regenerate with the pinned Open Toontown checkout and its Panda fork.
python -I -B tools/poster_test/reference.py ref/open-toontown tools/poster_test/vectors.tsv
"""
import builtins
import sys

sys.path.insert(0, sys.argv[1])
from toontown.toonbase import ToontownGlobals  # noqa: E402


class _Cfg:
    def GetBool(self, k, d=False): return d
    def GetInt(self, k, d=0): return d
    def GetString(self, k, d=''): return d
    def GetFloat(self, k, d=0.0): return d


class _HoodMgr:
    def getFullnameFromId(self, h): return ToontownGlobals.hoodNameMap[h][-1]


class _Cr:
    hoodMgr = _HoodMgr()


class _Base:
    cr = _Cr()
    config = _Cfg()
    def destroy(self): pass


builtins.base = _Base()
from toontown.quest import Quests  # noqa: E402

families = {'ForemanQuest', 'ForemanNewbieQuest', 'SupervisorQuest', 'SupervisorNewbieQuest',
            'CFOQuest', 'SkelecogQuest', 'SkelecogNewbieQuest', 'SkeleReviveQuest', 'SkelecogLevelQuest',
            'FactoryQuest', 'FactoryNewbieQuest', 'MintQuest', 'MintNewbieQuest'}

with open(sys.argv[2], 'w', encoding='utf-8', newline='') as output:
    for task_id, entry in sorted(Quests.QuestDict.items()):
        if Quests.OBSOLETE in entry:
            continue
        quest = Quests.getQuest(task_id)
        if type(quest).__name__ not in families:
            continue
        count = quest.getNumQuestItems()
        values = [task_id, count, quest.getObjectiveStrings()[0], quest.getLocationName(),
                  quest.getString(), quest.getPosterString(), quest.getHeadlineString()]
        for progress in [0, count - 1, count, count + 1]:
            desc = [task_id, 2001, 1000, 0, progress]
            values.append(quest.getProgressString(None, desc))
        output.write('\t'.join(map(str, values)) + '\n')
