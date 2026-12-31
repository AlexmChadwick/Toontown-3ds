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

## Linux verification on 2026-12-31

All five regression tests passed with the client code from f32147f5.
Clang 21 built the C++ fixtures with assertions, AddressSanitizer and
UndefinedBehaviorSanitizer enabled. The native builds and runs shared
the exclusive `/workspace/.native-build.lock`.

| Findings | Run | Result |
| --- | --- | --- |
| 1 | `SANITIZE=1 bash tools/perf_test/hidden_replay.sh "$TT_DATA"/zones/*.tsb` | Boarding requests, clock positions and closed doors followed the published facade in both slot orders, including pending and missing replacements. All 42,208 mask cases passed on 660 near and 660 far models across 17 streets. |
| 2, 4, 5 | `tools/perf_test/cog_elevator.cpp` linked with the production network readers | Passed both arrival orders, equal and wrapped ticks, first clock sync, rejected partial messages, both victory field orders and repeated generation. The room replay in `hidden_replay.sh` also passed four floors, sparse seats and release on entering battle. |
| 3 | `tools/anim_test/run.py` and `tools/anim_test/minigame_order_test.py` | Passed first placement, six consecutive Cannon poses in both eyes, map positions, shadows, Tug of War motion and main-loop ordering. The animation reader compared 79,234 key pairs across 2,442 clips. |

The stereo checks record submitted transforms on the host. Physical stereo,
live peers, sleep and resume, emulator captures and device budgets remain open.

### Full host and build results

The full Linux host run passed, including all 48 checks in
`tools/perf_test/round_host.sh`, the renderer, animation, zone, network,
collision, UI, battle, minigame and service tests. The optimized street
replay matched the sanitizer run. The 14,400-frame sweep found no lost
foreground chunks or submission count mismatches. At Loopy, the New
profile exceeded 8 MiB of simulated texture use in three frames at each
rate. The host publishes loads without device admission and fences.

Clean devkitARM 16.1.0 builds passed for the review head and the fixed
client. Both fixed packages passed their checks.

| Output | Bytes | Check |
| --- | ---: | --- |
| Review head `37bfefa0`, development | 15,681,056 | Clean build and memory call checks |
| Fixed `toontown3ds.3dsx` | 15,680,956 | Clean build, memory call checks and 4,093,028 bytes of ELF text, data and BSS |
| Fixed `toontown3ds-full.3dsx` | 1,140,802,440 | Same executable and icon as development, exact RomFS comparison of 8,635 files |

The host run exposed stale golf replay types and event timing, machine-specific
fixture paths and an ARM size probe that hid newlib's `fmemopen` declaration.
The updated tests use the production golf types, apply snapshots on a frame
update, resolve fixtures from `TT_UPSTREAM` or `ref/open-toontown` and compile
the probe with the client's GNU C++17 and hard-float flags. Full packaging now
accepts the existing `.tmz` and `.trt` files. No client or DC changes were needed
during verification. See the [test log](test-log.md) for hashes and fixture limits.

Ruff and mypy passed on the eight Python files checked. ShellCheck passed
on both changed runners. A second locked full build after lint fixes was
byte-identical. The optional world-detail hash check remains open. A fresh
Linux bake of zone 2200 validated structurally but differed from the stored
reference hash. The packaged data and expected hashes were left intact.
