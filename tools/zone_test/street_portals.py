"""Audit return cells and near-plane intersections with an installed data/zones directory."""

import math
import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "pipeline"))
import street_catalog
import tz


def links(root, branch):
    # Prefer the model origin. The three Cog HQ return links only have roots.
    anchors = {}
    for line in (root / f"{branch}.pts").read_text().splitlines():
        name, *pose = line.split()
        if name.startswith("linktunnel_"):
            target = int(name.split("_")[2])
            if target not in anchors or name.endswith("_origin"):
                anchors[target] = tuple(map(float, pose))
    return anchors


def triangles(blob, offset):
    h = tz.TTM_HEADER.unpack_from(blob, offset)
    verts = np.frombuffer(blob, "<i2", h[5] * 8, offset + h[15]).reshape(-1, 8)
    xyz = verts[:, :3] * h[7:10] + h[10:13]
    indices = np.frombuffer(blob, "<u2", h[6], offset + h[16])
    for batch in range(h[4]):
        base, _, start, count = struct.unpack_from(
            "<4I", blob, offset + h[14] + 24 * batch + 8
        )
        ids = indices[start : start + count].astype(int)
        if not h[2]:
            ids += base
        yield xyz[ids.reshape(-1, 3)]


def crosses_screen(face, bounds):
    """Does a straddling triangle cut the visible near rectangle?"""
    cuts = []
    for a, b in zip(face, np.roll(face, 1, axis=0)):
        if (a[2] < 1) != (b[2] < 1):
            cuts.append(a[:2] + (b[:2] - a[:2]) * ((1 - a[2]) / (b[2] - a[2])))
    lo, hi = 0.0, 1.0
    for start, end, limit in zip(*cuts, bounds):
        if start == end:
            if abs(start) > limit:
                hi = -1.0
            continue
        t0, t1 = sorted((s * limit - start) / (end - start) for s in (-1, 1))
        lo, hi = max(lo, t0), min(hi, t1)
    return lo <= hi


def near_cuts(blob, chunks, origin, forward, lod):
    # Test actual triangle cuts, including edges that span the entire screen
    # with both endpoints outside. Pad the horizontal extent for full stereo.
    eye = origin + 20 * forward + [0, 0, 12]
    right = np.array([-forward[1], forward[0], 0])
    depth = (origin + [0, 0, 2] - eye) / math.sqrt(500)
    basis = np.stack([right, np.cross(right, depth), depth], axis=1)
    half = math.tan(math.radians(40.2 / 2))
    bounds = np.array([half * 400 / 240 * 1.03, half])
    for chunk in chunks:
        if not chunk[lod + "size"]:
            continue
        for tri in triangles(blob, chunk[lod + "offset"]):
            view = (tri - eye) @ basis
            z = view[:, :, 2]
            for face in view[(z.min(axis=1) < 1) & (z.max(axis=1) >= 1)]:
                if crosses_screen(face, bounds):
                    yield chunk["zone"]


def audit(root):
    # Both endpoints of this cut lie outside the screen. Sliding it above
    # the top edge must remove it, while touching the border counts.
    face = np.array([[0.0, 0.0, 0.0], [-4.0, 0.0, 2.0], [4.0, 0.0, 2.0]])
    assert crosses_screen(face + [0, 1, 0], (1, 1))
    assert not crosses_screen(face + [0, 1.01, 0], (1, 1))
    mouths = gaps = 0
    for branch in street_catalog.ZONES:
        if branch in street_catalog.HOODS:
            continue
        blob = (root / f"{branch}.tz").read_bytes()
        zone = tz.validate(blob)
        anchors = links(root, branch)
        assert len(anchors) == 2, branch
        for target, (x, y, z, heading) in anchors.items():
            h = math.radians(heading)
            forward = np.array([-math.sin(h), math.cos(h), 0])
            origin = np.array([x, y, z])
            feet = origin + [0, 0, 0.025]
            cell = tz.cell_at(zone, *(feet + 5 * forward))
            assert cell is not None, (branch, target)
            mouth = zone["chunks"][cell]
            assert cell in mouth["vis"] and mouth["size"] and mouth["low_size"]
            assert mouth["zone"] in links(root, target // 100 * 100), (branch, target)
            inside = tz.cell_at(zone, *(feet - 6 * forward))
            assert inside in (None, cell), (branch, target, inside)
            gaps += inside is None
            chunks = [zone["chunks"][i] for i in mouth["vis"]]
            for lod in ("", "low_"):
                cuts = list(near_cuts(blob, chunks, origin, forward, lod))
                assert not cuts, (branch, target, lod, cuts)
            mouths += 1
    assert mouths == 34
    print(
        f"{mouths} return cells matched, {gaps} untagged tunnel floors, no visible near cuts"
    )


if __name__ == "__main__":
    audit(Path(sys.argv[1]))
