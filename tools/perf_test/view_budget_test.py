"""Asset-free regression checks for the host sweep accounting."""

import sys
import unittest
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from view_budget import LIMIT, STEPS, Cost, Counts, audit, submitted


class BudgetTests(unittest.TestCase):
    def test_resident_overruns(self):
        self.assertEqual(LIMIT, Cost(6 << 20, 8 << 20, 150, 15000))
        counts = Counts()
        counts.add(LIMIT, LIMIT)
        self.assertEqual(counts.over, 0)
        counts.add(LIMIT._replace(geometry=LIMIT.geometry + 1), LIMIT)
        self.assertEqual((counts.geometry_over, counts.texture_over), (1, 0))
        counts.add(LIMIT._replace(texture=LIMIT.texture + 1), LIMIT)
        counts.add(Cost(LIMIT.geometry + 3, LIMIT.texture + 2, 150, 15000), LIMIT)
        self.assertEqual(
            counts, Counts(4, 2, 2, 3, LIMIT.geometry + 3, LIMIT.texture + 2)
        )

    def test_hard_view_limits(self):
        for field in LIMIT._fields:
            with self.subTest(field=field), self.assertRaises(ValueError):
                over = LIMIT._replace(**{field: getattr(LIMIT, field) + 1})
                Counts().add(over, over)

    def test_view_requires_resident_bytes_and_matching_counts(self):
        for field in LIMIT._fields:
            with self.subTest(field=field), self.assertRaises(ValueError):
                Counts().add(
                    LIMIT._replace(**{field: getattr(LIMIT, field) - 1}), LIMIT
                )

    def test_actual_lod_and_copies(self):
        mesh = (Cost(32, 128, 3, 8), Cost(16, 64, 1, 2))
        plan = "cell 0 0:0/1* 1:1/0* 2:0/0* 3:0/0- 4:x/1 "
        self.assertEqual(submitted(plan, [mesh] * 5), Cost(80, 320, 7, 18))

    def test_trace_and_summary(self):
        trace = "view,mode,degrees,geometry,texture,draws,triangles,plan\n"
        summary = ""
        for mode, step in STEPS.items():
            for angle in range(0, 360, step):
                texture = LIMIT.texture + (angle == 0)
                trace += f"Loopy,{mode},{angle},64,{texture},1,2,cell 0 0:0/0*\n"
            for label in ("Loopy", "Total"):
                summary += f"{label} {mode} {360 // step} ... 1\n"
        mesh = Cost(64, 32, 1, 2)
        streets = {"Loopy": [(mesh, mesh)]}
        with redirect_stdout(StringIO()):
            self.assertEqual(audit(StringIO(trace), StringIO(summary), streets), 6)
            with self.assertRaisesRegex(ValueError, "counters disagree"):
                audit(
                    StringIO(trace),
                    StringIO(summary.replace("... 1", "... 0")),
                    streets,
                )
            with self.assertRaisesRegex(ValueError, "Incomplete orbit"):
                audit(StringIO(trace.rsplit("\n", 2)[0]), StringIO(summary), streets)
            with self.assertRaisesRegex(ValueError, "Unexpected frame"):
                audit(
                    StringIO(trace.replace("Old30,4,", "Old30,0,")),
                    StringIO(summary),
                    streets,
                )


if __name__ == "__main__":
    unittest.main()
