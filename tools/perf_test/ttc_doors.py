"""Check the first opaque surface at both TTC Toon HQ doors in each baked LOD."""
import argparse
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "pipeline"))
import tz

BATCH = struct.Struct("<H6B4I")
VERTEX = struct.Struct("<3h6x4B")


def hits(blob, offset, x, y, z, direction):
    """Intersect a ray parallel to Y with the triangles within three units of the door."""
    h = tz.TTM_HEADER.unpack_from(blob, offset)
    for batch in range(h[4]):
        texture, blend, flags, _, layer, _, _, first, _, start, count = BATCH.unpack_from(
            blob, offset + h[14] + batch * BATCH.size)
        if blend:
            continue
        for i in range(start, start + count, 3):
            ids = struct.unpack_from("<3H", blob, offset + h[16] + i * 2)
            vertices = [VERTEX.unpack_from(blob, offset + h[15] + 16 * (idx if h[2] & 1 else first + idx))
                        for idx in ids]
            # Project to XZ. Positive determinant faces an observer looking along +Y.
            a, b, c = [[v[k] * h[7 + k] + h[10 + k] for k in range(3)] for v in vertices]
            det = (b[0] - a[0]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[0] - a[0])
            if abs(det) < 1e-8 or (not (flags & 1) and det * direction < 0):
                continue
            u = ((x - a[0]) * (c[2] - a[2]) - (z - a[2]) * (c[0] - a[0])) / det
            v = ((z - a[2]) * (b[0] - a[0]) - (x - a[0]) * (b[2] - a[2])) / det
            if min(u, v, 1 - u - v) < -1e-6:
                continue
            depth = a[1] + u * (b[1] - a[1]) + v * (c[1] - a[1])
            if abs(depth - y) < 3:
                black = all(p[3:7] == (0, 0, 0, 255) for p in vertices)
                yield depth * direction, -layer, black, texture != 65535, batch


def check(blob):
    zone = tz.validate(blob)
    if zone["branch"] != 2000 or zone["version"] < 2:
        raise ValueError("expected a two-LOD TTC zone")
    failures = []
    for door, direction in enumerate((1, -1)):
        name = f"door_trigger_{door}".encode()
        trigger, = [t for t in zone["triggers"]
                    if t[7].split(b"\0")[0] == name and b"toon_landmark_hqTT" in t[8]]
        x, y, floor = (round((trigger[i] + trigger[i + 3]) / 2, 1) for i in range(3))
        for label, prefix in (("near", ""), ("far", "low_")):
            # Check every chunk, since changing grid size can split a building.
            surfaces = sorted((*hit, chunk["name"]) for chunk in zone["chunks"] if chunk[prefix + "size"]
                              for hit in hits(blob, chunk[prefix + "offset"], x, y, floor + 3, direction))
            tag = f"TTC door {door} {label} at x={x:g}, z={floor + 3:g}"
            if not surfaces:
                failures.append(f"{tag} has no opaque surface")
                continue
            depth, layer, black, textured, batch, chunk = surfaces[0]
            material = "black" if black else "textured" if textured else "vertex color"
            print(f"{tag} first {material} y={depth * direction:.3f}, {chunk} batch {batch}, layer {-layer}")
            if black:
                behind = next((f"y={d * direction:.3f}" for d, _, dark, tex, _, _ in surfaces if tex and not dark), "none")
                failures.append(f"{tag} is black, textured surface behind it at {behind}")
    if failures:
        raise ValueError("\n".join(failures))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("zone", type=Path, help="path to zones/2000.tz")
    try:
        check(parser.parse_args().zone.read_bytes())
    except ValueError as exc:
        sys.exit(str(exc))
