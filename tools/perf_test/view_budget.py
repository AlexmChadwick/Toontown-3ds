"""Audit view_sweep CSV against its summary and the installed street meshes."""

import argparse
import csv
import re
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import NamedTuple, TextIO

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "pipeline"))
import street_catalog
import tz

STREETS = {"Silly": 2100, "Loopy": 2200, "Punch": 2300}
STEPS = {"Old30": 4, "Ref60": 2, "Old60": 2, "Low60": 2, "New30": 4, "New60": 2}


class Cost(NamedTuple):
    geometry: int
    texture: int
    draws: int
    triangles: int


LIMIT = Cost(tz.GEOM_BUDGET, tz.TEX_BUDGET, tz.DRAW_BUDGET, 15000)
Meshes = list[tuple[Cost, Cost]]


def mesh_cost(stats: dict[str, int]) -> Cost:
    return Cost(
        stats["geometry_bytes"],
        stats["texture_bytes"],
        stats["batches"],
        stats["triangles"],
    )


def street_meshes(directory: Path) -> dict[str, Meshes]:
    # validate checks every cell's far set, including streets without an orbit.
    meshes = {}
    cells = 0
    for _, _, _, streets in street_catalog.HOODS.values():
        for branch in streets:
            path = directory / f"{branch}.tz"
            zone = tz.validate(path.read_bytes())
            if zone["branch"] != branch or zone["version"] not in (2, 3):
                raise ValueError(f"Unexpected street data in {path}")
            cells += len(zone["chunks"])
            meshes[branch] = [
                (mesh_cost(c["stats"]), mesh_cost(c["low_stats"]))
                for c in zone["chunks"]
            ]
    print(f"Validated far sets for {cells} cells across {len(meshes)} streets")
    return {label: meshes[branch] for label, branch in STREETS.items()}


def submitted(plan: str, meshes: Meshes) -> Cost:
    # The first LOD is resident. The requested LOD may still be loading.
    # TZ3 pool pages incur a separate linear copy for each submitted mesh.
    shown = [
        meshes[int(i)][int(lod)] for i, lod in re.findall(r"(\d+):([01])/[01]\*", plan)
    ]
    if not shown:
        raise ValueError(f"No submissions in {plan}")
    return Cost(*(sum(field) for field in zip(*shown)))


@dataclass
class Counts:
    frames: int = 0
    geometry_over: int = 0
    texture_over: int = 0
    over: int = 0
    peak_geometry: int = 0
    peak_texture: int = 0

    def add(self, resident: Cost, view: Cost) -> None:
        if (
            not 0 < view.draws <= LIMIT.draws
            or not 0 < view.triangles <= LIMIT.triangles
        ):
            raise ValueError(f"Invalid submission {view}")
        if view[2:] != resident[2:]:
            raise ValueError(f"Submission counts disagree {view} vs {resident}")
        if not (
            0 <= view.geometry <= min(resident.geometry, LIMIT.geometry)
            and 0 <= view.texture <= min(resident.texture, LIMIT.texture)
        ):
            raise ValueError(f"Invalid view memory {view} vs {resident}")
        self.frames += 1
        g = resident.geometry > LIMIT.geometry
        t = resident.texture > LIMIT.texture
        self.geometry_over += g
        self.texture_over += t
        self.over += g or t
        self.peak_geometry = max(self.peak_geometry, resident.geometry)
        self.peak_texture = max(self.peak_texture, resident.texture)


def audit(trace: TextIO, summary: TextIO, streets: dict[str, Meshes]) -> int:
    counts: dict[tuple[str, str], Counts] = {}
    for row in csv.DictReader(trace):
        label, mode = row["view"], row["mode"]
        current = counts.setdefault((label, mode), Counts())
        angle = int(row["degrees"])
        if mode not in STEPS or angle != current.frames * STEPS[mode] or angle >= 360:
            raise ValueError(f"Unexpected frame {label} {mode} {angle}")
        resident = Cost(*(int(row[key]) for key in Cost._fields))
        # Non-street views have no independent mesh table in this audit.
        view = (
            submitted(row["plan"], streets[label])
            if label in streets
            else Cost(0, 0, resident.draws, resident.triangles)
        )
        if resident.geometry > LIMIT.geometry or resident.texture > LIMIT.texture:
            print(
                f"{label} {mode} {angle} deg resident {resident.geometry}/{resident.texture}"
                + (
                    f" submitted {view.geometry}/{view.texture}"
                    if label in streets
                    else ""
                )
            )
        try:
            current.add(resident, view)
            counts.setdefault(("Total", mode), Counts()).add(resident, view)
        except ValueError as error:
            raise ValueError(f"{label} {mode} {angle} deg {error}") from error

    for label in streets:
        for mode, step in STEPS.items():
            if counts.get((label, mode), Counts()).frames != 360 // step:
                raise ValueError(f"Incomplete orbit {label} {mode}")
    overruns = 0
    for line in summary:
        fields = line.split()
        if not fields or fields[0] == "view":
            continue
        label, mode = fields[:2]
        result = counts.pop((label, mode))
        if (result.frames, result.over) != (int(fields[2]), int(fields[-1])):
            raise ValueError(f"Sweep counters disagree for {label} {mode}")
        if label == "Total":
            overruns += result.over
        if label in streets or label == "Total":
            print(
                f"{label} {mode} frames {result.frames} resident peak bytes "
                f"{result.peak_geometry}/{result.peak_texture} geometry over {result.geometry_over} "
                f"texture over {result.texture_over} either {result.over}"
            )
    if counts:
        raise ValueError(f"Missing summary rows {list(counts)}")
    return overruns


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("zones", type=Path)
    parser.add_argument("trace", type=Path)
    parser.add_argument("summary", type=Path)
    parser.add_argument(
        "--strict-resident",
        action="store_true",
        help="Fail on simulated host residency peaks as well as submitted view overruns",
    )
    args = parser.parse_args()
    with args.trace.open(newline="") as trace, args.summary.open() as summary:
        peaks = audit(trace, summary, street_meshes(args.zones))
    if args.strict_resident and peaks:
        sys.exit(f"{peaks} host frames exceeded resident memory budgets")
