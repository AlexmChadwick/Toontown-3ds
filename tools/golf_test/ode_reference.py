#!/usr/bin/env python3
"""Compare the native GPH1 ball recorder with the stock ODE golf recorder.

This deliberately calls GolfHoleBase.trackRecordBodyFlight instead of duplicating
its QuickStep setup or recording rules.  It is an offline test tool; the 3DS
runtime never imports Panda, ODE, BAM, or any upstream Python.
"""
import argparse
import json
import os
import struct
import subprocess
import sys
import types
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# The main checkout has ref/<submodule>; linked worktrees and clones reach it through ref/ref.
REF = ROOT / "ref" if (ROOT / "ref" / "open-toontown" / "toontown").is_dir() else ROOT / "ref" / "ref"
UPSTREAM = REF / "open-toontown"
RESOURCES = REF / "resources"

sys.path.insert(0, str(UPSTREAM))

# The physics modules import ToontownGlobals but do not use it.  The pinned
# server tree expects Panda's optional otp extension, which stock panda3d does
# not ship, so provide only that unused import here.
sys.modules["toontown.toonbase.ToontownGlobals"] = types.ModuleType("ToontownGlobals")

from direct.showbase import ShowBaseGlobal
from direct.showbase.DirectObject import DirectObject
from direct.directnotify import DirectNotifyGlobal
from panda3d.core import loadPrcFileData
from panda3d.ode import OdeUtil

loadPrcFileData("golf-ode-reference", "window-type none\naudio-library-name null\n"
                "model-path %s\nmodel-cache-dir /private/tmp/golf-ode-cache" % RESOURCES)
base = ShowBaseGlobal.ShowBase()

from toontown.golf import GolfGlobals, GolfHoleBase, PhysicsWorldBase

# These modules normally receive the ShowBase globals through the game launcher.
for module in (GolfHoleBase, PhysicsWorldBase):
    module.loader = base.loader
    module.render = base.render
    module.globalClock = ShowBaseGlobal.globalClock
    module.eventMgr = base.eventMgr


# GolfHoleBase supplies the golf-specific postStep/preStep implementation;
# PhysicsWorldBase supplies simulate().  The order is significant: putting the
# physics base first silently skips GolfHoleBase.postStep during recording.
class HoleHarness(DirectObject, GolfHoleBase.GolfHoleBase, PhysicsWorldBase.PhysicsWorldBase):
    notify = DirectNotifyGlobal.directNotify.newCategory("GolfOdeReference")

    def __init__(self, hole_id):
        DirectObject.__init__(self)
        PhysicsWorldBase.PhysicsWorldBase.__init__(self, 0)
        GolfHoleBase.GolfHoleBase.__init__(self, 0)
        self.holeInfo = GolfGlobals.HoleInfo[hole_id]
        self.ball = None
        self.rawRecording = []
        self._capturedRawRecording = False
        self.contactTrace = []

    def curGolfBall(self):
        return self.ball

    def postStep(self):
        # Retain a compact view of the actual ODE contact generation.  It is
        # diagnostic output for the host parity test, never runtime data.
        GolfHoleBase.GolfHoleBase.postStep(self)
        entries = []
        for entry in self.colEntries:
            entries.append({
                "ids": [self.space.getCollideId(entry.getGeom1()),
                        self.space.getCollideId(entry.getGeom2())],
                "points": [vec(entry.getContactPoint(i))
                           for i in range(entry.getNumContacts())],
                # Keep the narrow-phase result, not just its points.  A
                # sphere/mesh edge hit may retain the face normal while its
                # anchor and depth come from the closest edge point.
                "normals": [vec(entry.getContactGeom(i).getNormal())
                            for i in range(entry.getNumContacts())],
                "depths": [float(entry.getContactGeom(i).getDepth())
                           for i in range(entry.getNumContacts())],
                "sides": [[int(entry.getContactGeom(i).getSide1()),
                           int(entry.getContactGeom(i).getSide2())]
                          for i in range(entry.getNumContacts())],
            })
        self.contactTrace.append(entries)

    def loadBlockers(self):
        # DistributedGolfHoleAI.loadBlockers with golf-all-blockers left at its
        # stock false default.  The unusual scalar in HoleInfo[9] is normalized
        # here only because the pinned source assumes Python 2's loose usage.
        locators = {}
        locator_num = 1
        locator = self.hardSurfaceNodePath.find("**/locator%d" % locator_num)
        while not locator.isEmpty():
            locators[locator_num] = locator
            locator_num += 1
            locator = self.hardSurfaceNodePath.find("**/locator%d" % locator_num)
        blockers = self.holeInfo.get("blockers", ())
        if isinstance(blockers, int):
            blockers = (blockers,)
        for locator_num, locator in locators.items():
            if locator_num in blockers:
                locator.getChildren().wrtReparentTo(locator.getParent())
            else:
                locator.removeNode()
        self.hardSurfaceNodePath.flattenStrong()

    def processRecording(self, error_mult=1.0):
        # GolfHoleBase recursively calls self.processRecording() while reducing
        # the list.  Capture only the first invocation: later calls see an
        # already-pruned list and are not the integration reference.
        if not self._capturedRawRecording:
            self.rawRecording = list(self.recording)
            self._capturedRawRecording = True
        return GolfHoleBase.GolfHoleBase.processRecording(self, error_mult)

    def prepare(self):
        self.loadLevel()
        self.setupSimulation()
        self.ball = self.createSphere(self.world, self.space,
                                      GolfGlobals.GOLF_BALL_DENSITY,
                                      GolfGlobals.GOLF_BALL_RADIUS, 1)[1]
        self.createRays()
        tee = self.terrainModel.find("**/tee0")
        if tee.isEmpty():
            raise RuntimeError("hole has no tee0")
        return tee.getPos(), self.holeBottomPos


def vec(v):
    return [float(v[0]), float(v[1]), float(v[2])]


def make_cases(hole_id, tee, cup):
    dx, dy = cup[0] - tee[0], cup[1] - tee[1]
    def aim(x, y):
        length = (x * x + y * y) ** 0.5
        return [x / length, y / length]
    # The direct shots cover weak/normal/full swings.  The angled full swing is
    # intentional: its hard-surface rebound is a regression case, while holes 6
    # and 12 include slick collision meshes in the stock set.
    return [
        {"name": "direct-soft", "power": 18.0, "dir": aim(dx, dy)},
        {"name": "direct-normal", "power": 45.0, "dir": aim(dx, dy)},
        {"name": "direct-full", "power": 82.0, "dir": aim(dx, dy)},
        {"name": "bank-angle", "power": 72.0, "dir": aim(dx - 0.35 * dy, dy + 0.35 * dx)},
        # Starts directly over the bottom so the ball must cross the cup mesh;
        # this guards the in-hole branch as well as ordinary near-cup motion.
        {"name": "cup-drop", "power": 0.0, "dir": [0.0, 1.0],
         "start": [cup[0], cup[1], cup[2] + 2.0]},
    ]


def fixed_tee_case(case, tee):
    # Match Client::sendGolfSwing and assignRecordSwing locally. The 3DS
    # multiplies floats by 1000, truncates toward zero, then decodes to float.
    def f32(value):
        return struct.unpack("f", struct.pack("f", value))[0]

    def fixed(value):
        return f32(int(f32(f32(value) * 1000.0)) / 1000.0)

    start = tee + (0, 0, GolfGlobals.GOLF_BALL_RADIUS)
    return {**case, "start": list(map(fixed, start)), "dir": list(map(fixed, case["dir"]))}


def ode_movie(hole_id, case):
    harness = HoleHarness(hole_id)
    tee, cup = harness.prepare()
    start = tee + (0, 0, GolfGlobals.GOLF_BALL_RADIUS)
    if "start" in case:
        start.set(*case["start"])
    end = harness.trackRecordBodyFlight(harness.ball, 0.0, case["power"], start,
                                        case["dir"][0], case["dir"][1])
    frames = [[int(frame), float(x), float(y), float(z)]
              for frame, x, y, z in harness.rawRecording]
    movie = [[int(frame), float(x), float(y), float(z)]
             for frame, x, y, z in harness.recording]
    result = {
        "start": vec(start), "cup": vec(cup), "frames": frames, "movie": movie,
        "inCup": bool(harness.ballInHoleFrame), "final": vec(end),
        "ballInFrame": int(harness.ballInHoleFrame),
        "contacts": harness.contactTrace,
    }
    harness.delete()
    return result


def native_movie(binary, hole_id, case, reference, reduced=False):
    data = Path(os.environ.get("TT_DATA") or ROOT / "sdmc-out" / "3ds" / "toontown3ds" / "data")
    gph = data / "golf" / ("hole_%d.gph" % hole_id)
    if not gph.is_file():
        raise FileNotFoundError(f"Missing {gph}. Set TT_DATA to the baked data directory.")
    args = [str(binary), "--movie" if reduced else "--record", str(gph)]
    args += ["%.9g" % value for value in reference["start"]]
    args += ["%.9g" % case["power"], "%.9g" % case["dir"][0], "%.9g" % case["dir"][1]]
    args += ["%.9g" % value for value in reference["cup"]]
    output = subprocess.check_output(args, text=True)
    lines = output.splitlines()
    if not lines or not lines[0].startswith("inCup "):
        raise RuntimeError("bad native recorder output")
    frames = [[int(parts[0]), float(parts[1]), float(parts[2]), float(parts[3])]
              for parts in (line.split() for line in lines[1:])]
    return {"frames": frames, "inCup": lines[0] == "inCup 1"}


def verify_reduction(binary, hole_id, case, reference, native):
    # Feed the exact native float samples to the pinned movie reducer. This
    # isolates playback and wire frame selection from solver disagreements.
    class Recording:
        notify = HoleHarness.notify
        predict = GolfHoleBase.GolfHoleBase.predict
        processRecording = GolfHoleBase.GolfHoleBase.processRecording

    def point(frame):
        return (frame[0], *struct.unpack("3f", struct.pack("3f", *frame[1:])))

    expected = Recording()
    expected.recording = list(map(point, native["frames"]))
    expected.processRecording()
    actual = native_movie(binary, hole_id, case, reference, reduced=True)
    native["movie"] = actual["frames"]
    if (list(map(point, actual["frames"])) != expected.recording or
            actual["inCup"] != native["inCup"] or len(expected.recording) > 120):
        raise RuntimeError(f"native movie reduction differs on hole {hole_id} {case['name']}")


def compare(reference, native):
    by_frame = {frame[0]: frame for frame in native["frames"]}
    pairs = [(frame, by_frame[frame[0]]) for frame in reference["frames"]
             if frame[0] in by_frame]
    count = len(pairs)
    if not count:
        raise RuntimeError("empty movie")
    errors = []
    for a, b in pairs:
        errors.append(sum((a[axis] - b[axis]) ** 2 for axis in range(1, 4)) ** 0.5)
    # The shorter shot may stop while the other is still moving. Report both
    # the last common sample and the two actual endpoints.
    final_a, final_b = reference["frames"][-1], native["frames"][-1]
    final_error = sum((final_a[axis] - final_b[axis]) ** 2 for axis in range(1, 4)) ** 0.5
    result = {
        "framesCompared": count, "maxError": max(errors),
        "meanError": sum(errors) / len(errors), "finalError": final_error,
        "overlapEndError": errors[-1], "frameDelta": final_b[0] - final_a[0],
        "restMatch": final_a[0] == final_b[0],
        "inCupMatch": reference["inCup"] == native["inCup"],
        "bothCapped": final_a[0] == final_b[0] == 2099,
    }
    if "movie" in native:
        # DistributedGolfHoleAI.ballMovie2AI scores the penultimate point
        # of each reduced movie, even when the last point is different.
        def server_point(movie):
            return movie[max(0, len(movie) - 2)]
        a = server_point(reference["movie"])
        b = server_point(native["movie"])
        result["serverPointError"] = sum((a[i] - b[i]) ** 2 for i in range(1, 4)) ** 0.5
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--holes", default="1,6,9,12")
    parser.add_argument("--binary", default=str(ROOT / "tools" / "golf_test" / "out" / "golf_test"))
    parser.add_argument("--out", type=Path)
    parser.add_argument("--seed", type=int,
                        help="reset the ODE solver RNG before each putt for order-independent comparisons")
    parser.add_argument("--check-movie", action="store_true",
                        help="also compare reduced native movies to stock reduction of identical input")
    parser.add_argument("--fixed-tees", action="store_true",
                        help="compare only tee shots with the 3DS start and aim precision")
    args = parser.parse_args()
    if args.seed is not None and not 0 <= args.seed <= 0xffffffff:
        parser.error("--seed must be in the range 0..4294967295")
    binary = Path(args.binary)
    if not binary.exists():
        raise SystemExit("build tools/golf_test first")
    results = []
    for hole_id in (int(value) for value in args.holes.split(",")):
        probe = HoleHarness(hole_id)
        tee, cup = probe.prepare()
        probe.delete()
        for case in make_cases(hole_id, tee, cup):
            if args.fixed_tees:
                if "start" in case:  # The synthetic cup drop is not a tee shot.
                    continue
                case = fixed_tee_case(case, tee)
            if args.seed is not None:
                OdeUtil.randSetSeed(args.seed)
            reference = ode_movie(hole_id, case)
            native = native_movie(binary, hole_id, case, reference)
            if args.check_movie:
                verify_reduction(binary, hole_id, case, reference, native)
            result = {"hole": hole_id, "case": case, "ode": reference, "native": native}
            result["comparison"] = compare(reference, native)
            results.append(result)
    all_errors = [entry["comparison"] for entry in results]
    summary = {"putts": len(results),
               "maxError": max(item["maxError"] for item in all_errors),
               "meanError": sum(item["meanError"] for item in all_errors) / len(all_errors),
               "meanFinalError": sum(item["finalError"] for item in all_errors) / len(all_errors),
               "meanAbsFrameDelta": sum(abs(item["frameDelta"]) for item in all_errors) / len(all_errors),
               "restMatches": sum(item["restMatch"] for item in all_errors),
               "bothCapped": sum(item["bothCapped"] for item in all_errors),
               "inCupMatches": sum(item["inCupMatch"] for item in all_errors)}
    if args.check_movie:
        summary["meanServerPointError"] = sum(item["serverPointError"] for item in all_errors) / len(all_errors)
    report = {"seedPerShot": args.seed, "checkedMovie": args.check_movie,
              "fixedTees": args.fixed_tees, "summary": summary, "putts": results}
    if args.out:
        args.out.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
    if args.check_movie:
        print(f"Stock reducer matched all {len(results)} native movies. "
              f"Mean server point error {summary['meanServerPointError']:.6f}")
    print("ODE parity: putts={putts} max={maxError:.6f} mean={meanError:.6f} "
          "mean-final={meanFinalError:.6f} mean-frame-delta={meanAbsFrameDelta:.2f} "
          "rest={restMatches}/{putts} (both capped={bothCapped}) in-cup={inCupMatches}/{putts}".format(**summary))


if __name__ == "__main__":
    main()
