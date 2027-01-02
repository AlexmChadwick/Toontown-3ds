"""Pin the Photo Fun log arguments that the devkitARM toolchain warns about."""
from pathlib import Path
import re
import unittest


class PhotoGameFormat(unittest.TestCase):
    def test_ai_score_log_avid_cast(self):
        # devkitARM typedefs uint32_t as long unsigned int, so a bare uint32_t
        # argument to %u triggers -Wformat and the build must stay warning-free
        # (QA-20261119-1963 finding 3, photo_game.cpp:123).
        src = (Path(__file__).resolve().parents[1] / "source/game/photo_game.cpp").read_text()
        m = re.search(r'TT_LOG\("mgpass: photo AI score av=%u[^"]*",\s*([^,]+),', src)
        self.assertIsNotNone(m, "onAIScore log call")
        arg = m.group(1).strip()
        self.assertIn("avId", arg)
        self.assertIn("unsigned", arg, "av=%u needs an unsigned int argument on devkitARM")


if __name__ == "__main__":
    unittest.main()
