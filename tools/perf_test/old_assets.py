"""Count static workloads, not frame timings. Run with python3 -I -B and an SD data root."""
import argparse
import hashlib
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "pipeline"))
import tz


def mesh(blob, offset=0):
    h = tz.TTM_HEADER.unpack_from(blob, offset)
    if h[:2] != (b"TTM1", 1) or h[6] % 3:
        raise ValueError("expected a TTM1 triangle list")
    tex = [tz.TTM_TEX.unpack_from(blob, offset + h[13] + i * tz.TTM_TEX.size)
           for i in range(h[3])]
    return (h[4], h[5], h[6] // 3, 16 * h[5] + 2 * h[6],
            sum(t[7] for t in tex), sum(t[7] for t in tex if t[2] in (12, 13)))


def report(label, models):
    print(label, *map(sum, zip(*models)))


def check_suit_slots(model, blob):
    """SuitActors overrides department cloth and hand tint, or a skeleton's tie."""
    header = tz.TTM_HEADER.unpack_from(blob)
    batch = struct.Struct("<4xBxB13xI")  # render::Batch: tint, texSlot, numIndices
    slots = set()
    for i in range(header[4]):
        tint, texture, indices = batch.unpack_from(blob, header[14] + i * batch.size)
        if indices:
            slots.add((tint, texture))
    required = {(0, 4)} if "_skeleton_" in model.stem else {(0, 1), (0, 2), (0, 3), (4, 0)}
    if not required.issubset(slots):
        raise ValueError(f"{model}: missing (tint, texture) slots {sorted(required - slots)}")


def clips(model, vertices):
    """Check that all morph tracks match this mesh. Keep timing and head attachment for comparison."""
    tracks = {}
    for path in sorted(model.parent.glob(model.stem + "_*.tta")):
        with path.open("rb") as src:
            magic, version, flags, nv, frames, _, fps, start, stride, attach = struct.unpack(
                "<4sHHIHHf24xIII8x", src.read(64))
            size = path.stat().st_size
            if (magic != b"TTA1" or version != 1 or nv != vertices or stride != nv * 8
                    or not frames or fps <= 0 or start + frames * stride > size):
                raise ValueError(f"invalid morph track: {path}")
            # Two matching LODs can both be missing the joint used by drawReal.
            if not (flags & 1) and "_skeleton_" not in model.stem:
                raise ValueError(f"missing head attachment: {path}")
            if flags & 1:
                src.seek(attach)
                joints = src.read(48 * frames)
                if attach < start + frames * stride or len(joints) != 48 * frames:
                    raise ValueError(f"invalid attachment: {path}")
            else:
                joints = None
            tracks[path.stem[len(model.stem) + 1:]] = (frames, fps, joints)
    required = {"lose"} if "_lose_" in model.stem else {"neutral", "walk"}
    if not required.issubset(tracks):
        raise ValueError(f"missing base tracks: {model}")
    return tracks


def suits(root):
    pairs = 0
    base = {"full": 0, "low": 0}
    per_body = {"full": 0, "low": 0}
    shared = {"full": [], "low": []}
    for body in "ABC":
        for variant in ("", "_skeleton"):
            stem = f"suit{body}{variant}"
            for suffix in ("", "_lose"):
                for lod in ("full", "low"):
                    model = root / f"{stem}{suffix}_{lod}.ttm"
                    blob = model.read_bytes()
                    stats = mesh(blob)
                    check_suit_slots(model, blob)
                    tracks = clips(model, stats[1])
                    # Anim::load places every morph frame in linear memory.
                    # Use all baked actions as a ceiling, not a gameplay trace.
                    actions = []
                    for name, (frames, _, _) in tracks.items():
                        size = frames * stats[1] * 8
                        if suffix or name in ("neutral", "walk"):
                            base[lod] += size
                        else:
                            actions.append(size)
                    per_body[lod] += sum(sorted(actions, reverse=True)[:10])
                    shared[lod].extend(actions)
                    if lod == "full":
                        reference = tracks
                    elif tracks != reference:
                        raise ValueError(f"clip names, timing or attachments differ: {model}")
                    else:
                        pairs += len(tracks)
                    if not suffix:
                        report(model.stem, [stats])
                        if stem == "suitC":
                            heads = [mesh((root / f"head_{code}.ttm").read_bytes())
                                     for code in ("f", "bf", "cc", "sc")]
                            report("four_C_with_heads_" + lod, [stats] * 4 + heads)
    print("matched full/low clip pairs:", pairs)
    print("LOD base_frames_B base_plus_10_per_body_B base_plus_8_shared_B")
    for lod in base:
        print(lod, base[lod], base[lod] + per_body[lod],
              base[lod] + sum(sorted(shared[lod], reverse=True)[:8]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path)
    data = parser.parse_args().data
    blob = (data / "zones/2000.tz").read_bytes()
    zone = tz.validate(blob)
    print("2000.tz sha256:", hashlib.sha256(blob).hexdigest())
    print("TZ version, chunks, bytes:", zone["version"], len(zone["chunks"]), len(blob))
    print("workload batches vertices triangles geom_B tex_B etc_B")
    for prefix in ("", "low_"):
        report("TTC_" + ("far" if prefix else "near"),
               [mesh(blob, c[prefix + "offset"]) for c in zone["chunks"] if c[prefix + "size"]])
    for lod in ("500", "250"):
        report("toon_" + lod, [mesh((data / "toon" / f"{part}_{lod}.ttm").read_bytes())
                              for part in ("legs_m", "torso_ms", "head_dls")])
    suits(data / "suit")


if __name__ == "__main__":
    main()
