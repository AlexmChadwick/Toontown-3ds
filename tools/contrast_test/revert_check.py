#!/usr/bin/env python3
"""Undo each contrast fix in a copy of source/ and check that the contrast test then fails.

  revert_check.py [--jobs N] [name ...]

Each entry names the report finding (QA-20261119-1755 A, QA-20261119-1772 B), the file, the shipped
text and the text before the fix. An entry whose shipped text is gone is an error, so the list
cannot go stale unnoticed.
"""
import argparse
import concurrent.futures
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BATTLE, SHOP, MINI = 'ui/battle_panel.cpp', 'ui/shop_panel.cpp', 'ui/minigame_purchase_panel.cpp'
THEME, TAILOR, CLOSET = 'ui/theme.cpp', 'ui/tailor_panel.cpp', 'ui/closet_panel.cpp'
PAGES = 'ui/book_pages/'
SOFT = 'theme::rgb(0x78, 0x66, 0x55)'  # kInkSoft before the fixes
LOCKED_INK = 'profile_.trackAccess[t] ? theme::kInk : ' + SOFT

REVERTS = [
    ('A1 B3 laff count badge', BATTLE, 'tw + 4, 9, 3, theme::kPaper, 0.58f);', 'tw + 4, 9, 3, theme::kPaper, 0.1f);'),
    ('A2 soft ink', 'ui/theme.h', 'kInkSoft = rgb(0x56, 0x45, 0x36)', 'kInkSoft = rgb(0x78, 0x66, 0x55)'),
    ('A2 B4 Sound fill', THEME, 'track == 3 ? mix(color, kPaper, 0.20f) : color', 'color'),
    ('A2 shop track ink', SHOP, 'kNameX + 4, y + 4, 0.5f, 0.4f, 0.4f, kInk);',
     'kNameX + 4, y + 4, 0.5f, 0.4f, 0.4f, ' + LOCKED_INK + ');'),
    ('A2 shop track fill', SHOP, 'theme::shopTrackFill(t, profile_.trackAccess[t])', 'theme::kTrackColors[t]'),
    ('A2 shop cells', SHOP, 'y + 4, 0.4f, kInk, x',
     'y + 4, 0.4f, canBuy || bought ? kInk : theme::rgb(0x78, 0x66, 0x55), x'),
    ('A2 shop note', SHOP, 'note_[0] ? theme::kRedDark', 'note_[0] ? theme::kRed'),
    ('A2 minigame track ink', MINI, 'kNameX + 4, y + 4, 0.5f, 0.4f, 0.4f, theme::kInk);',
     'kNameX + 4, y + 4, 0.5f, 0.4f, 0.4f, ' + LOCKED_INK + ');'),
    ('A2 minigame track fill', MINI, 'theme::shopTrackFill(t, profile_.trackAccess[t])', 'theme::kTrackColors[t]'),
    ('A2 minigame cells', MINI, 'y + 4, 0.4f, theme::kInk, x',
     'y + 4, 0.4f, canBuy || hasBought ? theme::kInk : theme::rgb(0x78, 0x66, 0x55), x'),
    ('A2 minigame note', MINI, 'note_[0] ? theme::kRedDark', 'note_[0] ? theme::kRed'),
    ('A2 B4 gag table fill', 'ui/gag_table.cpp', 'theme::shopTrackFill(t, have)',
     'have ? col : theme::mix(col, theme::kPaper, 0.55f)'),
    ('A2 gag table ink', 'ui/gag_table.cpp', 'theme::kTextSmall, theme::kInk, kPillW',
     'theme::kTextSmall, have ? theme::kInk : ' + SOFT + ', kPillW'),
    ('B11 training note', 'ui/gag_table.cpp', 'theme::shade(col, 0.40f)', 'theme::shade(col, 0.55f)'),
    ('A2 B9 options Off', PAGES + 'page_options.cpp', 'theme::kTextSmall, theme::kInk, 48',
     'theme::kTextSmall, on ? theme::kInk : theme::rgb(0x78, 0x66, 0x55), 48'),
    ('A2 B9 options Open', PAGES + 'page_options.cpp', 'theme::kTextTiny, theme::kInk, 30',
     'theme::kTextTiny, d.available ? theme::kGreenDark : theme::kInkSoft, 30'),
    ('A2 group place', PAGES + 'page_groups.cpp', 'theme::kTextTiny, theme::kInk, 200',
     'theme::kTextTiny, theme::rgb(0x78, 0x66, 0x55), 200'),
    ('A2 B10 Mini-Golf', PAGES + 'page_trophies.cpp', 'theme::kInk, "Mini-Golf"', 'theme::kGreenDark, "Mini-Golf"'),
    ('B5 Cog quotas', PAGES + 'page_cogs.cpp', 'theme::kInk, cellW - 6, "%u of %d"',
     'theme::kRedDark, cellW - 6, "%u of %d"'),
    ('A2 B6 tailor Done', TAILOR, 'kButtonY + 8, 0.52f, th::kInk', 'kButtonY + 8, 0.52f, th::kWhite'),
    ('A2 B6 closet Done', CLOSET, '0.52f, th::kInk', '0.52f, th::kWhite'),
    ('B15 color tabs', 'render/ui.cpp', 'on ? theme::kYellow : theme::kBlueDark,', 'on ? theme::kYellow : theme::kBlue,'),
    ('B1 unusable gag counts', BATTLE, 
     'theme::kWhite, ok[t][l] ? theme::rgb(0x00, 0x2A, 0x55) : theme::rgb(0x20, 0x20, 0x20));',
     'ok[t][l] ? theme::kWhite : theme::rgb(0xFF, 0xFF, 0xFF, 0x60), '
     'ok[t][l] ? theme::rgb(0x00, 0x2A, 0x55) : theme::rgb(0x20, 0x20, 0x20, 0x60));'),
    ('B1 gag count color', BATTLE, 'theme::kWhite, ok[t][l] ?', 'ok[t][l] ? theme::kWhite : theme::kInkSoft, ok[t][l] ?'),
    ('B2 small button color', BATTLE, 'enabled ? theme::kWhite : theme::rgb(0xD8', 'enabled ? kInk : theme::rgb(0xD8'),
    ('battle track label color', BATTLE, 'ls, kInk,', 'ls, owned[t] ? kInk : ' + SOFT + ','),
    ('grey pill ink', THEME, 'style == Pill::Red ? kWhite : kInk;',
     'style == Pill::Red ? kWhite : style == Pill::Grey ? rgb(0x78, 0x66, 0x55) : kInk;'),
    ('B4 battle SOS card', BATTLE, 'theme::shopTrackFill(def->track, true)', 'theme::kTrackColors[def->track]'),
    ('B4 SOS page card', PAGES + 'page_sos.cpp', 'theme::shopTrackFill(def->track, true)', 'theme::kTrackColors[def->track]'),
    ('B4 track choice', 'ui/quest_panel.cpp', 'theme::shopTrackFill(t, true)', 'theme::kTrackColors[t]'),
    ('B7 book close', 'ui/book.cpp', '30, 18, 5, theme::kRedDark', '30, 18, 5, theme::kRed'),
    ('B7 closet Cancel', CLOSET, 'th::kRedDark, th::shade(th::kRedDark, 0.72f)', 'th::kRed, th::kRedDark'),
    ('B7 tailor Cancel', TAILOR, 'th::kRedDark, th::shade(th::kRedDark, 0.72f)', 'th::kRed, th::kRedDark'),
    ('B7 tailor timer', TAILOR, '100, 20, 7, th::kRedDark', '100, 20, 7, th::kRed'),
    ('B7 clerk timer', 'ui/service_clerk_panel.cpp', 'low ? theme::kRedDark : theme::kYellow',
     'low ? theme::kRed : theme::kYellow'),
    ('B8 red pill', THEME, 'rgb(0xC4, 0x36, 0x29), rgb(0xB4, 0x2C, 0x20), rgb(0x8C, 0x1A, 0x12)',
     'rgb(0xF6, 0x70, 0x5E), rgb(0xE8, 0x48, 0x38), rgb(0xA8, 0x20, 0x16)'),
    ('B8 red pill gloss', THEME, 'style == Pill::Red ? 0.08f : 0.45f', '0.45f'),
    ('B8 shop Cancel', THEME, 'rgb(0xC8, 0x40, 0x2F), rgb(0xB8, 0x32, 0x26),', 'rgb(0xF6, 0x80, 0x6C), rgb(0xE8, 0x48, 0x38),'),
    ('B12 reward line', PAGES + 'page_quests.cpp', 'kRewardRed = theme::kRedDark;', 'kRewardRed = theme::rgb(0xCC, 0x4C, 0x4C);'),
    ('B13 SpeedChat title', 'ui/chat_menu.cpp', 'kTitle = theme::kInk', 'kTitle = theme::kBlueDark'),
    ('B13 locked emote', 'ui/chat_menu.cpp', 'C2D_Color32(0x48, 0x48, 0x48, 0xFF)', 'C2D_Color32(0x66, 0x66, 0x66, 0xFF)'),
    ('B14 submenu arrow', 'ui/theme.h', 'kScArrow = kBlueDark', 'kScArrow = rgb(0x80, 0x80, 0xFF)'),
    ('B16 catch card', 'ui/hud.cpp', '0.08f, theme::kGreenDark', '0.08f, C2D_Color32f(0.2f, 0.8f, 0.4f, 1.0f)'),
    ('B17 golf exit', 'ui/hud.cpp', '0.42f, theme::pillInk(theme::Pill::Yellow), 70.0f', '0.42f, theme::kWhite, 70.0f'),
    ('B18 shop sign', 'ui/purchase_art.cpp', 'theme::kInk, theme::kPaper, w - h * 0.6f',
     'theme::rgb(0x99, 0x33, 0x00), theme::rgb(0, 0, 0, 0), w - h * 0.6f'),
    ('B19 jellybean count', 'ui/purchase_art.cpp', 'kOutline = theme::rgb(0x00, 0x00, 0x00)',
     'kOutline = theme::rgb(0x00, 0x00, 0x00, 0x00)'),
    ('B20 Shuffle', 'game/front_end.cpp', 'kWhite, label, kCaptionOutline', 'kWhite, label'),
    ('B21 fishing labels', 'ui/fishing_panel.cpp', 'theme::kWhite, C2D_Color32(0, 0, 0, 0xFF), flags',
     'theme::kWhite, C2D_Color32(0, 0, 0, 0x00), flags'),
    ('B22 countdown', 'ui/toontown_timer.cpp', 'seconds <= 5 ? theme::kRedDark', 'seconds <= 5 ? C2D_Color32(0xFF, 0, 0, 0xFF)'),
    ('poster ink', PAGES + 'page_quests.cpp', 'rgb(0x40, 0x35, 0x2A)', 'rgb(0x4C, 0x40, 0x33)'),
    ('complete poster ink', PAGES + 'page_quests.cpp', 'rgb(0x00, 0x3A, 0x00)', 'rgb(0x00, 0x4C, 0x00)'),
    ('tab gloss', 'ui/map_controls.h', '0xa02f25', '0xc64335'),
    ('target stripe', BATTLE, 'kCogW - 2, 2, 1, theme::kRed', 'kCogW - 2, 3, 1, theme::kRed'),
    ('status line', BATTLE, 'text(6, 0, 0.44f', 'text(6, -1, 0.44f'),
    ('thin posters', PAGES + 'page_quests.cpp', 'cardH < 44.0f || ', ''),
    ('B24 chip over the reward bar', BATTLE, '            C2D_Text t;\n            textCache_.parse(&t, buf_, label, 1024);\n            theme::textCentered(t, kValueX',
     '            theme::roundRect(kBarX + kBarW * 0.5f - 39, y + 1, 78, kBarH, 4, theme::kPaper, 0.57f);\n'
     '            C2D_Text t;\n            textCache_.parse(&t, buf_, label, 1024);\n            theme::textCentered(t, kValueX'),
]


def build(source, out, only=None):
    env = dict(os.environ, CONTRAST_SOURCE=str(source), CONTRAST_OUT=str(out))
    env.pop('CONTRAST_ONLY', None)
    if only:
        env['CONTRAST_ONLY'] = ' '.join(only)
        env['JOBS'] = '1'
    return subprocess.run([ROOT / 'tools/contrast_test/run.sh'], env=env, text=True, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT)


def check(entry, base, work):
    name, file, new, old = entry
    here = Path(tempfile.mkdtemp(dir=work))
    source, out = here / 'source', here / 'out'
    shutil.copytree(ROOT / 'source', source)
    shutil.copytree(base, out, symlinks=True)
    text = (source / file).read_text()
    if text.count(new) < 1:
        return name, False, f'{file} no longer has: {new}'
    (source / file).write_text(text.replace(new, old))
    # A header reaches every file that draws with it.
    files = [f'{source}/{file}'] if file.endswith('.cpp') else ['tools/contrast_test/contrast_test.cpp'] + sorted(
        str(p) for d in ('ui', 'ui/book_pages', 'render', 'game') for p in (source / d).glob('*.cpp')
        if 'ui/' in str(p) or p.name in ('ui.cpp', 'front_end.cpp'))
    done = build(source, out, files)
    fails = [x for x in done.stdout.splitlines() if x.startswith('FAIL')]
    shutil.rmtree(here)
    if done.returncode and fails:
        return name, True, f'{len(fails)} failures, first {fails[0][5:]}'
    return name, False, 'the test still passes' if not done.returncode else done.stdout[-600:]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('names', nargs='*')
    args = ap.parse_args()
    todo = [e for e in REVERTS if not args.names or any(n in e[0] for n in args.names)]
    with tempfile.TemporaryDirectory(prefix='contrast-revert.') as work:
        base = Path(work) / 'base'
        done = build('source', base)
        if done.returncode:
            sys.exit('the unchanged tree fails:\n' + done.stdout[-2000:])
        print([x for x in done.stdout.splitlines() if x.startswith('contrast:')][-1])
        bad = 0
        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            for name, ok, note in pool.map(lambda e: check(e, base, work), todo):
                print(f'{"caught" if ok else "MISSED"}  {name}: {note}', flush=True)
                bad += not ok
    print(f'{len(todo) - bad} of {len(todo)} reverted fixes are caught')
    sys.exit(bad != 0)


if __name__ == '__main__':
    main()
