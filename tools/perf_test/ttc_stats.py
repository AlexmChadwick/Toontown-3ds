"""Report all TTC pose samples, including entry, from one SHA-prefixed fidelity log."""
import argparse
from pathlib import Path
import re


VIEWS = ("ttc_near", "ttc_mid", "ttc_far", "ttc_tree")
ROW = re.compile(r"(stats|prof): \[view: (ttc_\w+)\] (.*)")


def summarize(log):
    sha, _, body = log.partition("\n")
    if not re.fullmatch(r"[0-9a-f]{40}", sha):
        raise ValueError("expected the tested commit on line 1")
    boots = re.findall(r"boot: (Old|New) 3DS, romfs 00000000", body)
    if len(boots) != 1 or body.count("autotest: finished") != 1:
        raise ValueError("expected one boot and a completed autotest")

    fps = []
    memory = []
    hitches = []
    missing = set(VIEWS)
    pending = None
    for kind, view, text in ROW.findall(body):
        if view not in VIEWS:
            continue
        if kind == "prof":
            if text.startswith("hitch "):
                hitch = re.match(r"hitch total ([\d.]+) ", text)
                if not hitch:
                    raise ValueError(f"{view}: malformed hitch: {text}")
                hitches.append(float(hitch[1]))
            continue
        rate = re.match(r"fps ([\d.]+) ", text)
        mem = re.match(r"heap (\d+)K linfree (\d+)K vramfree (\d+)K", text)
        if rate and pending is None:
            fps.append(float(rate[1]))
            pending = view
        elif mem and pending == view:
            memory.append(tuple(map(int, mem.groups())))
            missing.discard(view)
            pending = None
        else:
            raise ValueError(f"{view}: unexpected or unpaired stats: {text}")
    if pending or missing:
        raise ValueError("missing or incomplete TTC stats")

    heap, linear, vram = zip(*memory)
    print(sha)
    print(f"{boots[0]} 3DS TTC fixed poses: {len(fps)} samples, fps {min(fps):.1f} to {max(fps):.1f}")
    print(f"KiB: heap used max {max(heap)}, linear free min {min(linear)}, VRAM free min {min(vram)}")
    print(f"Logged hitches: {len(hitches)}, over 100 ms: {sum(t > 100 for t in hitches)}, "
          f"largest ms: {max(hitches) if hitches else 'none'}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    args = parser.parse_args()
    try:
        summarize(args.log.read_text(errors="replace"))
    except (OSError, ValueError) as error:
        parser.error(str(error))
