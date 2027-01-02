"""Check small bottom LCD labels against the fills used by the draw calls."""
from pathlib import Path
import re
import unittest


UI = Path(__file__).resolve().parents[1] / "source/ui"
THEME = (UI / "theme.h").read_text()


def rgb(args):
    return tuple(int(component, 0) for component in args.split(","))


COLORS = {name: rgb(value) for name, value in
          re.findall(r"constexpr u32 (k\w+) = rgb\(([^)]+)\)", THEME)}


def luminance(color):
    channels = [component / 255 for component in color]
    return sum(weight * (c / 12.92 if c <= .04045 else ((c + .055) / 1.055) ** 2.4)
               for weight, c in zip((.2126, .7152, .0722), channels))


def _split_top(s, sep=","):
    # Split on top-level `sep`, ignoring separators inside brackets or calls.
    parts, depth, cur = [], 0, ""
    for ch in s:
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        if ch == sep and depth == 0:
            parts.append(cur)
            cur = ""
        else:
            cur += ch
    parts.append(cur)
    return [p.strip() for p in parts]


def _ternary(s):
    # Return (cond, a, b) for a top-level `cond ? a : b`, else None. Namespace
    # separators (`theme::x`) are not ternary colons.
    depth, q = 0, -1
    for i, ch in enumerate(s):
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        elif ch == "?" and depth == 0:
            q = i
            break
    if q < 0:
        return None
    depth, nested = 0, 0
    for i in range(q + 1, len(s)):
        ch = s[i]
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        elif ch == "?" and depth == 0:
            nested += 1
        elif ch == ":" and depth == 0:
            if (i + 1 < len(s) and s[i + 1] == ":") or (i > 0 and s[i - 1] == ":"):
                continue
            if nested == 0:
                return s[:q], s[q + 1:i], s[i + 1:]
            nested -= 1
    return None


def _leaf_inks(expr):
    """Every colour name an ink expression can take (all ternary branches)."""
    expr = expr.strip()
    tern = _ternary(expr)
    if tern:
        _, a, b = tern
        return _leaf_inks(a) + _leaf_inks(b)
    return [expr.replace("theme::", "").strip()]


def _neg(cond):
    """The negated form of a ternary condition, for branch pairing."""
    cond = cond.strip()
    if cond.startswith("not "):
        return cond[4:].strip()
    if cond.startswith("!"):
        return cond[1:].strip()
    return "not " + cond


def _cond_branches(expr):
    """Split a colour expression into [(condition or None, colour name), ...]."""
    expr = expr.strip()
    tern = _ternary(expr)
    if not tern:
        return [(None, expr.replace("theme::", "").strip())]
    cond, a, b = tern
    cond = re.sub(r"\s+", " ", cond.strip())
    return ([(cond, name) for name in _leaf_inks(a)]
            + [(_neg(cond), name) for name in _leaf_inks(b)])


def _pill_ink(theme_cpp, style):
    """Resolve pillInk(style) to a colour name by walking its ternary chain."""
    m = re.search(r"u32 pillInk\(Pill style\)\s*\{\s*return (.+?);\s*\}", theme_cpp, re.S)
    if not m:
        raise ValueError("pillInk body not found")
    expr = m.group(1).strip()
    while True:
        tern = _ternary(expr)
        if not tern:
            return expr.replace("theme::", "").strip()
        cond, a, b = tern
        cm = re.fullmatch(r"style == Pill::(\w+)", cond.strip())
        if not cm:
            raise ValueError("unsupported pillInk condition: " + cond)
        expr = (a if cm.group(1) == style else b).strip()


def _pill_stops(theme_cpp, theme_h, style):
    """Top/mid/bottom face stops of kPills[style]; the enum order comes from theme.h."""
    enum = re.search(r"enum class Pill : u8 \{([^}]+)\}", theme_h).group(1)
    names = [n.strip() for n in enum.split(",") if n.strip()]
    body = re.search(r"kPills\[\d+\] = \{(.*?)\};", theme_cpp, re.S).group(1)
    entries = re.findall(r"\{([^}]+)\}", body)
    colors = [rgb(a) for a in re.findall(r"rgb\(([^)]+)\)", entries[names.index(style)])]
    # PillColors is {outline, top, mid, bottom}; labels sit on the face, not the outline.
    return colors[1:]


def _face_stops(face):
    """top/mid/foot stops of a baked map control face; the enum order is in map_controls.h."""
    text = (UI / "map_controls.h").read_text()
    enum = re.search(r"enum Face \{([^}]+)\}", text).group(1)
    names = [n.strip() for n in enum.split(",") if n.strip() and n.strip() != "Count"]
    body = re.search(r"kFaces\[Count\] = \{(.*?)\};", text, re.S).group(1)
    entries = re.findall(r"\{([^}]+)\}", body)
    fields = [f.strip() for f in entries[names.index(face)].split(",")]
    # Sprite is {x, y, w, h, radius, rim, top, mid, foot} with packed RGB hex.
    return [tuple(int(fields[i], 16) >> shift & 255 for shift in (16, 8, 0)) for i in (6, 7, 8)]


class ThemeEval:
    """Evaluate the small set of colour expressions the UI draw calls use, so a
    test can recompute the exact fill a label sits on instead of hardcoding it."""

    def __init__(self, theme_cpp):
        tracks = re.search(r"kTrackColors\[7\] = \{([^}]+)", THEME)[1]
        self.tracks = [rgb(a) for a in re.findall(r"rgb\(([^)]+)\)", tracks)]
        self.paper = COLORS["kPaper"]
        locked, sound = map(float, re.findall(r"mix\(color, kPaper, ([.0-9]+)f\)", theme_cpp))
        self.locked, self.sound = locked, sound
        self.blue = int(re.search(r"track == (\d+) \? mix", theme_cpp)[1])
        self.locals = {}

    def mix(self, a, b, t):
        return tuple(int(ca + (cb - ca) * t + 0.5) for ca, cb in zip(a, b))

    def shade(self, c, s):
        return tuple(int(x * s) for x in c)

    def shop_fill(self, track, unlocked):
        color = self.tracks[track]
        if not unlocked:
            return self.mix(color, self.paper, self.locked)
        return self.mix(color, self.paper, self.sound) if track == self.blue else color

    def _int(self, expr, track):
        expr = expr.strip()
        if expr in ("r.track", "def->track", "t", "track"):
            return track
        return int(expr, 0)

    def colors(self, expr, track):
        # Every colour `expr` can take for this track (all ternary branches).
        expr = expr.strip()
        tern = _ternary(expr)
        if tern:
            _, a, b = tern
            return self.colors(a, track) + self.colors(b, track)
        m = re.match(r"^(?:theme::)?(\w+)\((.*)\)$", expr, re.S)
        if m:
            name, args = m.group(1), m.group(2)
            parts = _split_top(args)
            if name == "rgb":
                return [tuple(int(x, 0) for x in parts)]
            if name == "shopTrackFill":
                flag = parts[1].strip()
                if flag not in ("true", "false"):
                    raise ValueError("shopTrackFill flag must be a literal bool: " + flag)
                return [self.shop_fill(self._int(parts[0], track), flag == "true")]
            if name == "shade":
                scale = float(parts[1].rstrip("f"))
                return [self.shade(c, scale) for c in self.colors(parts[0], track)]
            if name == "mix":
                t = float(parts[2].rstrip("f"))
                return [self.mix(a, b, t) for a in self.colors(parts[0], track)
                        for b in self.colors(parts[1], track)]
            raise ValueError("unsupported call " + name)
        m = re.match(r"^(?:theme::)?kTrackColors\[(.+)\]$", expr)
        if m:
            return [self.tracks[self._int(m.group(1), track)]]
        name = expr.replace("theme::", "").strip()
        if name in self.locals:
            return self.colors(self.locals[name], track)
        if name in COLORS:
            return [COLORS[name]]
        raise ValueError("unsupported expression " + expr)


class LcdContrast(unittest.TestCase):
    def check_pair(self, ink, fill):
        lo, hi = sorted(map(luminance, (COLORS[ink], fill)))
        self.assertGreaterEqual((hi + .05) / (lo + .05), 4.5, (ink, fill))

    def check_rgb(self, ink, fill):
        lo, hi = sorted(map(luminance, (ink, fill)))
        self.assertGreaterEqual((hi + .05) / (lo + .05), 4.5, (ink, fill))

    def theme_eval(self, region, names):
        ev = ThemeEval((UI / "theme.cpp").read_text())
        for name in names:
            m = re.search(r"const u32 " + name + r" = (.+);", region)
            self.assertIsNotNone(m, "local " + name)
            ev.locals[name] = m.group(1)
        return ev

    def test_reward_exp_bar(self):
        # The centred exp label sits on the filled bar or the trough depending on
        # progress, so its ink must clear 4.5:1 on both, for every track. The fills
        # are read from the draw calls, so reverting to a dark trough or the raw
        # track colour fails here.
        panel = (UI / "battle_panel.cpp").read_text()
        region = panel[panel.index("RewardPanel.incrementExp"):
                       panel.index("drawToons(v, pad::battle::kToonsRewardX")]
        ev = self.theme_eval(region, ["col"])
        trough = re.search(r"roundRect\(kBarX, y \+ 1, kBarW, kBarH, 4, (.+?)\);", region).group(1)
        fill = re.search(r"roundRect\(kBarX \+ 1, y \+ 2, \(kBarW - 2\) \* f, kBarH - 2, 3, (.+?), 0\.55f\)",
                         region).group(1)
        ink = re.search(r"textCentered\(t, kBarX \+ kBarW \* 0\.5f, y \+ 0\.5f, 0\.38f, ([^,]+),",
                        region).group(1)
        for track in range(7):
            for ink_rgb in ev.colors(ink, track):
                for part, expr in (("fill", fill), ("trough", trough)):
                    for bg in ev.colors(expr, track):
                        with self.subTest(track=track, ink=ink_rgb, part=part, bg=bg):
                            self.check_rgb(ink_rgb, bg)

    def test_sos_card_header(self):
        # The SOS card header strip carries the kInk track name on the track fill,
        # the yellow fallback, or kGreyDark when the card is not callable, so the
        # ink must clear 4.5:1 on each. The fill is read from the draw call, so
        # reverting to the raw track colour (Sound 3.88:1) fails here.
        panel = (UI / "battle_panel.cpp").read_text()
        region = panel[panel.index("void BattlePanel::drawSos"):
                       panel.index("void BattlePanel::drawFire")]
        ev = self.theme_eval(region, ["col", "head"])
        header = re.search(r"roundRect\(cx \+ 1, cy \+ 1, pad::battle::kCardW - 2, 14, 5, (.+?)\);",
                           region).group(1)
        ink = re.search(r"centered\(cx \+ pad::battle::kCardW \* 0\.5f, cy \+ 1, 0\.36f, ([^,]+),",
                        region).group(1)
        for track in range(7):
            for ink_rgb in ev.colors(ink, track):
                for bg in ev.colors(header, track):
                    with self.subTest(track=track, ink=ink_rgb, bg=bg):
                        self.check_rgb(ink_rgb, bg)

    def test_battle(self):
        panel = (UI / "battle_panel.cpp").read_text()
        for label in ("Fire", "Lured"):
            with self.subTest(label=label):
                fill, ink = re.search(
                    r'roundRect\(rx[^;]+theme::(k\w+), [^;]+;\s*'
                    r'text\(rx[^;]+?\b(k\w+), "' + label + r'"\)', panel).groups()
                self.check_pair(ink, COLORS[fill])
        fill = re.search(r'v.rewardSent \? theme::kGrey : theme::(k\w+)', panel)[1]
        ink = re.search(r'\b(k\w+), pad::battle::kContinueW - 8, "Continue"', panel)[1]
        self.check_pair(ink, COLORS[fill])
        # The inactive Cog name sits on the kGrey card; active sits on kPaper.
        # The name must not use kInkSoft and its ink must clear 4.5:1 on both cards.
        name_call = re.search(r'textFit\(name, rx, kCogY \+ 1[^;]+;', panel).group()
        self.assertNotIn("kInkSoft", name_call, "Cog name must not use kInkSoft")
        name_ink = re.search(r"textFit\(name, rx, kCogY \+ 1, [^,]+, (?:theme::)?(k\w+),", name_call)
        self.assertIsNotNone(name_ink, "Cog name ink")
        card = re.search(r'c\.active \? theme::(k\w+) : theme::(k\w+)', panel).groups()
        for fill_name in card:
            with self.subTest(cog_card=fill_name):
                self.check_pair(name_ink.group(1), COLORS[fill_name])

    def check_ink_expr(self, expr, fill_expr):
        # Every ink a draw call can use must clear 4.5:1 on the fill it sits on,
        # with both sides read from the calls. Ternary branches pair by condition:
        # a branch whose condition negates a fill branch's condition never sits on
        # that fill, so flipping either condition changes the pairs and fails here.
        # A side without a ternary is checked against every branch of the other.
        self.assertNotIn("kInkSoft", expr, expr)
        for icond, ink in _cond_branches(expr):
            self.assertIn(ink, COLORS)
            for fcond, fill in _cond_branches(fill_expr):
                if icond is not None and fcond is not None and icond == _neg(fcond):
                    continue
                with self.subTest(ink=ink, fill=fill):
                    self.check_pair(ink, COLORS[fill])

    def test_battle_grey_cards(self):
        # The level under an inactive Cog name, the name and calls left on an
        # uncallable SOS card and the laff count of a toon that ran all sit on a
        # kGrey card and must clear 4.5:1 there.
        panel = (UI / "battle_panel.cpp").read_text()
        cog_card = re.search(r"!?c\.active \? theme::k\w+ : theme::k\w+", panel).group()
        level = re.search(r'text\(rx, kCogY \+ 10, 0\.32f, ([^,]+), "Level %d"', panel).group(1)
        self.check_ink_expr(level, cog_card)
        sos_card = re.search(r"roundRect\(cx \+ 1, cy \+ 1, pad::battle::kCardW - 2, "
                             r"pad::battle::kCardH - 2, 5, ((?:!)?ok \? theme::k\w+ : theme::k\w+)\)",
                             panel).group(1)
        name = re.search(r"cy \+ 17, 0\.38f, ([^,]+),", panel).group(1)
        self.check_ink_expr(name, sos_card)
        left = re.search(r"cy \+ 47, 0\.34f, ([^,]+),", panel).group(1)
        self.check_ink_expr(left, sos_card)
        # The laff count over the fallback card (the art case keeps its own tint):
        # red only for a present low toon, the other ink on the gone and present card.
        hp = re.search(r"textCentered\(hpText, mx, kBtnY \+ ch \* 0\.68f, 0\.34f, ([^,]+),",
                       panel).group(1)
        self.assertNotIn("kInkSoft", hp, hp)
        self.assertIn("!gone", hp, "the low-laff ink must be gated on the toon being present")
        gone_fill, present_fill = re.search(
            r"theme::paper\(x, kBtnY, cw, ch, 5\.0f, gone \? theme::(k\w+) : theme::(k\w+)",
            panel).groups()
        low_ink, rest_ink = re.search(r"\? theme::(k\w+) : (?:theme::)?(k\w+)$", hp).groups()
        self.check_pair(rest_ink, COLORS[gone_fill])
        self.check_pair(rest_ink, COLORS[present_fill])
        self.check_pair(low_ink, COLORS[present_fill])

    def test_shops(self):
        tracks = re.search(r"kTrackColors\[7\] = \{([^}]+)", THEME)[1]
        colors = [rgb(args) for args in re.findall(r"rgb\(([^)]+)\)", tracks)]
        self.assertEqual(len(colors), 7)
        theme = (UI / "theme.cpp").read_text()
        locked, sound = map(float, re.findall(r"mix\(color, kPaper, ([.0-9]+)f\)", theme))
        blue = int(re.search(r"track == (\d+) \? mix", theme)[1])
        for file in ("shop_panel.cpp", "minigame_purchase_panel.cpp"):
            panel = (UI / file).read_text()
            self.assertIn("theme::shopTrackFill(t, profile_.trackAccess[t])", panel)
            ink = re.search(r"DrawText\(&trackText_[^;]+theme::(k\w+)\);", panel)[1]
            error = re.search(r"note_\[0\] \? theme::(k\w+) :", panel)[1]
            self.check_pair(error, COLORS["kPaper"])
            for i, color in enumerate(colors):
                for mix in (locked, sound if i == blue else 0):
                    with self.subTest(shop=file, track=i, paper=mix):
                        fill = tuple(int(c + (p - c) * mix + .5)
                                     for c, p in zip(color, COLORS["kPaper"]))
                        self.check_pair(ink, fill)

    def test_cell_text(self):
        # Every gag cell draws its have/max count or locked dash in one ink. The cell
        # text must not use kInkSoft, and the ink read from the call must clear 4.5:1
        # against all four cell faces: locked mix, bought yellow, buyable mix, paper shade.
        shop = (UI / "shop_panel.cpp").read_text()
        cell_locked = float(re.search(r"kTrackColors\[t\], theme::kPaper, ([.0-9]+)f", shop)[1])
        cell_buyable = float(re.search(r"kTrackColors\[t\], theme::kWhite, ([.0-9]+)f", shop)[1])
        tracks = re.search(r"kTrackColors\[7\] = \{([^}]+)", THEME)[1]
        track_colors = [rgb(args) for args in re.findall(r"rgb\(([^)]+)\)", tracks)]
        for file in ("shop_panel.cpp", "minigame_purchase_panel.cpp"):
            panel = (UI / file).read_text()
            call = re.search(r"DrawText\(&cellText_[^;]+;", panel).group()
            self.assertNotIn("kInkSoft", call, f"{file} cell text must not use kInkSoft")
            ink = re.search(r"(?:theme::)?(k\w+)\s*\)\s*;\s*$", call)
            self.assertIsNotNone(ink, f"{file} cell text ink")
            faces = [("paper_shade", COLORS["kPaperShade"]), ("yellow", COLORS["kYellow"])]
            for i, color in enumerate(track_colors):
                faces.append((f"locked_{i}", tuple(
                    int(c + (p - c) * cell_locked + .5)
                    for c, p in zip(color, COLORS["kPaper"]))))
                faces.append((f"buyable_{i}", tuple(
                    int(c + (w - c) * cell_buyable + .5)
                    for c, w in zip(color, COLORS["kWhite"]))))
            for name, fill in faces:
                with self.subTest(shop=file, face=name):
                    self.check_pair(ink.group(1), fill)

    def test_cancel_button(self):
        # The Cancel label is white on the red purchase button gradient. Check the ink
        # against every gradient stop (top, mid, bottom) extracted from theme.cpp.
        theme = (UI / "theme.cpp").read_text()
        stops = re.search(r"kRedBtn = \{[^}]*rgb\(([^)]+)\), rgb\(([^)]+)\), rgb\(([^)]+)\),\s*"
                          r"rgb\(([^)]+)\)\}", theme).groups()
        outline, top, mid, bottom = (rgb(s) for s in stops)
        for file in ("shop_panel.cpp", "minigame_purchase_panel.cpp"):
            panel = (UI / file).read_text()
            ink = re.search(r"textCentered\(btnText_\[3\][^;]+?theme::(k\w+),", panel)[1]
            for name, fill in (("top", top), ("mid", mid), ("bottom", bottom)):
                with self.subTest(shop=file, stop=name):
                    self.check_pair(ink, fill)


    def test_map_hood_labels(self):
        # The eight teleport hood labels sit in the upper half of their pill (text
        # top at kRowY + 3 in a kRowH - 2 tall pill), on the baked Here / Away faces
        # destination() draws or the pill() gradient fallback. Every ink branch must
        # clear 4.5:1 on the top and mid stops of each; kInkSoft was 3.63:1 on the
        # grey mid stop (QA-20261119-1963 finding 1).
        view = (UI / "map_view.cpp").read_text()
        m = re.search(r"textCentered\(gHoods\[i\],.*?0\.48f,\s*(.+?),\s*kHoodW - 10\)", view, re.S)
        self.assertIsNotNone(m, "hood label draw call")
        theme_cpp = (UI / "theme.cpp").read_text()
        theme_h = (UI / "theme.h").read_text()
        fills = []
        for face in ("Here", "Away"):
            fills += [(face + "_" + n, s) for n, s in zip(("top", "mid"), _face_stops(face)[:2])]
        for style in ("Cyan", "Grey"):
            stops = _pill_stops(theme_cpp, theme_h, style)
            fills += [("pill" + style + "_" + n, s) for n, s in zip(("top", "mid"), stops[:2])]
        for ink in _leaf_inks(m.group(1)):
            self.assertIn(ink, COLORS)
            for name, fill in fills:
                with self.subTest(ink=ink, face=name):
                    self.check_pair(ink, fill)

    def test_options_stepper_ink(self):
        # The Options page steppers draw their label and value on the left paper
        # card. The disabled ink was kGreyDark, 3.39:1 on kPaper; every branch must
        # clear 4.5:1 on the card fill (QA-20261119-1963 finding 1).
        page = (UI / "book_pages/page_options.cpp").read_text()
        card = re.search(r"theme::paper\(10, 26, 145, 178, 7\.0f, theme::(k\w+),", page)
        self.assertIsNotNone(card, "options left card")
        fill = COLORS[card.group(1)]
        label = re.search(r'text_\.draw\(16, ty \+ 2, theme::kTextSmall, (.+?), "%s", label\)', page)
        value = re.search(r"text_\.centered\(\(kMinusX \+ kStepW \+ kPlusX\).*?kTextTiny,\s*(.+?),"
                          r"\s*kPlusX - kMinusX - kStepW \+ 2,", page, re.S)
        for part, m in (("label", label), ("value", value)):
            self.assertIsNotNone(m, part + " draw call")
            for ink in _leaf_inks(m.group(1)):
                self.assertIn(ink, COLORS)
                with self.subTest(part=part, ink=ink):
                    self.check_pair(ink, fill)

    def test_pill_grey_ink(self):
        # pillInk(Pill::Grey) labels sit on the grey pill gradient (Options steppers,
        # clerk and front-end buttons) or on the baked Locked face (the Map home
        # button). kInkSoft was 2.15:1 on the gradient foot, so the resolved ink must
        # clear 4.5:1 on every stop it can sit on (QA-20261119-1963 finding 1).
        theme_cpp = (UI / "theme.cpp").read_text()
        theme_h = (UI / "theme.h").read_text()
        ink = _pill_ink(theme_cpp, "Grey")
        self.assertIn(ink, COLORS)
        stops = [("pill_" + n, s) for n, s in zip(("top", "mid", "bottom"),
                                                   _pill_stops(theme_cpp, theme_h, "Grey"))]
        stops += [("locked_" + n, s) for n, s in zip(("top", "mid", "foot"), _face_stops("Locked"))]
        for name, fill in stops:
            with self.subTest(face=name):
                self.check_pair(ink, fill)
        # The other styles keep their existing inks.
        self.assertEqual(_pill_ink(theme_cpp, "Red"), "kWhite")
        self.assertEqual(_pill_ink(theme_cpp, "Yellow"), "kInk")
        self.assertEqual(_pill_ink(theme_cpp, "Cyan"), "kInk")


if __name__ == "__main__":
    unittest.main()
