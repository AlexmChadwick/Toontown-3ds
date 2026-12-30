# QA fixes: 3DS rendering

Source: the 3ds-render review of 37bfefa0 (4 major, 1 minor). Each finding is
fixed in the shared path that caused it, with a host test that fails without
the fix.

| Finding | Fix | Commit | Test |
| --- | --- | --- | --- |
| 1. Major: boarding and clocks can belong to a hidden building | One rule, `CogBuildings::cabSlot`, admits an elevator only when its building owns the block and that building's facade is published. Boarding, countdown clocks and drawn cab doors use it. `sendCogElevatorBoard` refuses a replaced building's elevator. A Toon door whose replacement is pending or missing says it is closed. | a07ceadd | `interaction` in `tools/perf_test/hidden_replay.cpp` |
| 2. Major: equal server timestamps select different facades | Buildings keep the server tick, widened past the 16-bit wrap. `newerCogOwner` compares ticks, then object IDs. Unsynced states compare wire bits and are widened at the first sync. | 50aa6c45 (tick and order), a07ceadd (facades use it) | `blockOwners` in `tools/perf_test/cog_elevator.cpp` |
| 3. Major: minigame participants render from stale coordinates | `placeExternal` publishes the drawn pose, and the main loop calls it once before the eye loop. The first placement snaps. Tug of War pulls, which arrive as steps, are still walked. | a3ef6cee | `tools/anim_test/remote_test.cpp`, `tools/anim_test/minigame_order_test.py` |
| 4. Major: a rejected rider update still moves players | `setToons` and `setVictorList` need whole IDs and every field. Live building, elevator and interior messages parse into a copy that replaces the live object only on success. | e20f28f7 | 9d32d23a, `rejectedMessages` in `tools/perf_test/cog_elevator.cpp` |
| 5. Minor: victory duration depends on field order | Victor presence is decided once, after the whole message. Generating the same transition again keeps it. | 921834c8 | `victoryOrder` in `tools/perf_test/cog_elevator.cpp` |

The review flagged no slop to remove.

## Behaviour to know

- A street without a `.tsb` file, or with a missing landmark, has no boardable
  Cog elevator. It used to accept boarding at an invisible one.
- The minigame order check reads `source/main.cpp`, since the main loop does
  not build on the host. The pose test covers coordinates, not the live loop.
