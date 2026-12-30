# QA fixes for the 3DS performance branch

Source: the QA report `3ds-perf.md` of December 29, 2026, on
`astra/3ds-perf-20261228` at ece8a5b2. The report numbers its findings
1 to 4. The fixes are on `astra/3ds-perf-qafix-final-20261230`.

| Finding | Commit | Regression test |
| --- | --- | --- |
| 1, Major: a reloaded main zone gets several upload allowances before its first frame begin | 1bbf0891 | `reloadedZone` in `tools/perf_test/zone_fence.cpp`, plus the start order check in `tools/perf_test/run.sh` |
| 2, Major: a visible swap that cannot fit retries forever | ecf97b33 | `settledSwap` and `coverageReserve` in `tools/perf_test/zone_fence.cpp` |
| 3, minor: the early battle exit test has no playing track | eec9c808 | `battleOpening` in `tools/perf_test/audio_target.cpp` |
| 4, minor: a full worker queue still allocates preview buffers | e11d2d41 | the full queue section of `tools/perf_test/asset_open.cpp` |

## What changed

1. The upload allowance belongs to the main place's `Zone` and survives
   `unload` and `load`. Sharing starts just before the frame loop, and
   only a successful frame begin renews it. Mesh retirement still waits
   for the new zone's own first fence. Boot streaming, blocking loads and
   facility rooms keep a separate allowance. The test covers a reload
   with a pending upload, repeated updates without a frame begin and the
   eventual success, on both models at 30 and 60.
2. When the meshes that must stay on screen leave no room for the swap,
   the zone keeps the current LOD, evicts nothing and stops reporting
   that it is loading. A new plan, view or change in space clears that
   decision. Near upgrades also leave room for first meshes the view
   still lacks. The test holds the view fixed for 130 fences, checks that
   the background fill runs, then turns away and requires the upgrade.
   Geometry and texture limits are tested separately.
3. The test starts a place track and checks that its stream, file
   position and volume stay unchanged through a queued and a ready
   cancellation. It then checks that every loader slot is free. The
   runtime was already correct here, so only the test changed.
4. The loader checks for a free slot before it allocates. Only the main
   thread fills slots, so the answer holds until the request. The test
   counts allocations and requires none on rejection, and checks that a
   failed allocation leaves the slot free.

The report lists no separate prose or visual problems to remove.

## Verification

December 30, 2026, on Linux at 97df8dc3. Host checks and an ARM build only.
Results and limits are in the `docs/test-log.md` entry for that date.

Each fix was undone alone in a scratch copy, and its test had to fail:

| Finding | Change undone | Result |
| --- | --- | --- |
| 1 | share the allowance only after the zone's own first fence | `reloadedZone` fails |
| 2 | never settle a swap that cannot fit | `settledSwap` fails |
| 2 | never retry after the view or space changes | `settledSwap` fails |
| 2 | no space reserved for missing coverage | `coverageReserve` fails |
| 3 | stop the place track while the preview is pending | `battleOpening` fails |
| 4 | allocate before the slot check, for reads and for prefixes | `asset_open` fails for both |

## Still owed

Every item under Owed (hardware) in the report is still open. No physical
Old or New 3DS, lid or emulator run was part of this work.
