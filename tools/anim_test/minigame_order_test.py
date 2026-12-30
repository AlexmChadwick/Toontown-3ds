#!/usr/bin/env python3
"""The main loop must publish game-owned poses once, before either eye reads one."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    text = (ROOT / "source/main.cpp").read_text()
    order = ("remoteToons.update(dt)", "minigame.update(net,", "remoteToons.placeExternal(",
             "for (int e = 0; e < eyes; e++)", "remoteToons.selectVisible(", "remoteToons.shadowPositions(",
             "remoteToons.draw(renderer,", "remoteToons.addBalloons(")
    at = []
    for call in order:
        assert text.count(call) == 1, f"expected one {call}"
        at.append(text.index(call))
    assert at == sorted(at), dict(zip(order, at))
    print("minigame pose order: PASS")


if __name__ == "__main__":
    main()
