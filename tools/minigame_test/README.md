# Trolley protocol replays

Run `bash tools/minigame_test/run.sh` from the checkout on Linux with
Clang and its address and undefined behavior sanitizers. The runner uses
a temporary directory under `TMPDIR`. Use the shared native build lock on
hosts that require it.

The checked-in messages need no server or Python runtime. Set `OTT` to the
Open Toontown checkout and `PY` to a Python interpreter with Panda3D
1.10.15 to regenerate and compare the recordings before compilation.

```sh
OTT="$PWD/ref/open-toontown" PY="$PWD/.venv/bin/python" bash tools/minigame_test/run.sh
```

`record.py` runs selected stock AI methods from revision `2b366a23` with
controlled participants, game state, clock, task scheduling and random
draws. It packs their `sendUpdate` arguments using Panda and the stock
DC files. The game object ID is 1001 and the players start at 42. The
recorder also checks score and timing decisions that do not appear in
the game messages. To inspect a change, run
`"$PY" -I -B tools/minigame_test/record.py "$OTT"` and compare its output
with `messages.inc`.

`replay.cpp` feeds the payloads to the native minigame field reader,
advances the games and checks outgoing datagrams. The test replaces
device input, assets, rendering and transport. It calls game handlers
directly where the session normally dispatches events. It does not run
Astron, exercise scheduling over a live network or verify artwork.

The recordings capture replies the stock AI sends after accepting client
reports on trust. A matching reply or returned score proves the message
exchange decoded and was answered, not that the AI independently validated
the report. The AI computes points from reported hits, times, forces,
coordinates and indices and sends awards through purchase.
